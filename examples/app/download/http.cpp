#include "http.h"
#include <algorithm>
#include <chrono>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

static constexpr auto   Timeout = std::chrono::seconds(20); // for one step, like connecting or the next piece of data
static constexpr int    CancelMs = 100;
static constexpr int    MaxRedirects = 5;
static constexpr size_t MaxHeadSize = 0x10000;
static constexpr size_t UntilEnd = SIZE_MAX;

// of the ssl service, see https://switchbrew.org/wiki/Error_codes
static constexpr Result SslWouldBlock = MAKERESULT(123, 204);
static constexpr Result SslBadCertificate = MAKERESULT(123, 207); // not in that list. it's from curl for the switch 1
static constexpr Result SslWrongName = MAKERESULT(123, 301);
static constexpr Result SslExpired = MAKERESULT(123, 303);

struct Address
{
    bool        IsSecure;
    std::string Server; // the host, and the port if the url has one
    std::string Host, Port, Path;
};

struct Answer
{
    int         Code;
    std::string Status; // the code and what it means, like 404 Not Found
    std::string Location, Type, Length, Encoding, Transfer;
};

enum class Step { Done, Again, Failed };

struct Connection
{
    HttpDownload* Download;
    Address       To = {};
    int           Socket = -1;
    SslContext    Context = {};
    SslConnection Ssl = {};
    char          Buffer[0x4000]; // received but not used yet, from Start to End
    size_t        Start = 0, End = 0;
    size_t        HeadLeft = MaxHeadSize;

    ~Connection()
    {
        if (serviceIsActive(&Ssl.s))
            sslConnectionClose(&Ssl);
        if (serviceIsActive(&Context.s))
            sslContextClose(&Context);
        if (Socket >= 0)
            close(Socket);
    }

    bool Fail(const char* format, ...) __attribute__((format(printf, 2, 3)))
    {
        char text[512];
        va_list args;
        va_start(args, format);
        vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        Download->Error = text;
        return false;
    }

    bool FailBad() { return Fail("%s sent an answer that isn't valid", To.Host.c_str()); }
    bool FailEarly() { return Fail("%s closed the connection too early", To.Host.c_str()); }
    bool FailSize() { return Fail("The file is larger than %zu MB", HttpDownload::MaxSize / 1000000); }

    Step CheckSocket(ssize_t result)
    {
        if (result >= 0)
            return Step::Done;
        if (errno == EAGAIN)
            return Step::Again;
        Fail("The connection to %s failed: %s", To.Host.c_str(), strerror(errno));
        return Step::Failed;
    }

    Step CheckSsl(Result rc)
    {
        if (R_SUCCEEDED(rc))
            return Step::Done;
        if (R_VALUE(rc) == SslWouldBlock)
            return Step::Again;
        Fail("The secure connection to %s failed: 0x%x", To.Host.c_str(), rc);
        return Step::Failed;
    }

    // a step never waits, so everything can be cancelled and has a time limit, also when the network is gone after sleep
    template<typename F> bool Repeat(short events, F&& step)
    {
        const auto end = std::chrono::steady_clock::now() + Timeout;
        while (!Download->IsCancelled)
        {
            const Step result = step();
            if (result != Step::Again)
                return result == Step::Done;
            if (std::chrono::steady_clock::now() > end)
                return Fail("%s doesn't answer", To.Host.c_str());
            pollfd wait = { Socket, events, 0 };
            poll(&wait, 1, CancelMs);
        }
        return false;
    }

    // ---- the address

    bool SetAddress(const std::string& url)
    {
        To.IsSecure = strncasecmp(url.c_str(), "https://", 8) == 0;
        if (!To.IsSecure && strncasecmp(url.c_str(), "http://", 7) != 0)
            return Fail("The address has to start with https:// or http://");
        const size_t start = To.IsSecure ? 8 : 7;
        const size_t end = std::min(url.find_first_of("/?#", start), url.size());
        To.Server = url.substr(start, end - start);
        const size_t colon = To.Server.find(':');
        To.Host = To.Server.substr(0, colon);
        To.Port = colon != std::string::npos ? To.Server.substr(colon + 1) : To.IsSecure ? "443" : "80";
        const auto is_name = [](unsigned char c) { return isalnum(c) || c == '-' || c == '.' || c == '_'; };
        const auto is_digit = [](unsigned char c) { return isdigit(c) != 0; };
        if (To.Host.empty() || To.Host.size() > 253 || !std::all_of(To.Host.begin(), To.Host.end(), is_name) ||
            To.Port.empty() || To.Port.size() > 5 || !std::all_of(To.Port.begin(), To.Port.end(), is_digit))
            return Fail("The address has no valid server name");

        // a space, a line break or a letter like an umlaut can't be in the request as it is
        To.Path = url[end] == '/' ? "" : "/";
        for (size_t i = end; i < url.size() && url[i] != '#'; i++)
        {
            char text[4] = { url[i] };
            if (url[i] <= ' ' || url[i] > '~')
                snprintf(text, sizeof(text), "%%%02X", (unsigned char)url[i]);
            To.Path += text;
        }
        return true;
    }

    // a redirect can leave out what stays the same
    std::string CompleteUrl(const std::string& url) const
    {
        const size_t mark = url.find_first_of(":/?#");
        if (mark != std::string::npos && url[mark] == ':')
            return url;
        const std::string scheme = To.IsSecure ? "https:" : "http:";
        if (url.compare(0, 2, "//") == 0)
            return scheme + url;
        const std::string path = To.Path.substr(0, To.Path.find('?'));
        const std::string same = url[0] == '/' ? "" : url[0] == '?' ? path : path.substr(0, path.rfind('/') + 1);
        return scheme + "//" + To.Server + same + url;
    }

    // ---- the connection

    bool Connect()
    {
        addrinfo hints = {}, *list = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        // this can wait for a long time, and only ends early with the handle
        Download->Lookup = resolverGetCancelHandle();
        const bool is_found = !Download->IsCancelled && getaddrinfo(To.Host.c_str(), To.Port.c_str(), &hints, &list) == 0;
        Download->Lookup = 0;
        if (!is_found)
            return Fail("Can't find %s. Is the console online?", To.Host.c_str());
        bool is_connected = false;
        for (const addrinfo* info = list; info != nullptr && !is_connected; info = info->ai_next)
            is_connected = ConnectTo(*info);
        freeaddrinfo(list);
        return is_connected && (!To.IsSecure || StartSsl());
    }

    bool ConnectTo(const addrinfo& info)
    {
        if (Socket >= 0)
            close(Socket);
        Socket = socket(info.ai_family, info.ai_socktype, 0);
        if (Socket < 0 || fcntl(Socket, F_SETFL, O_NONBLOCK) != 0 ||
            (connect(Socket, info.ai_addr, info.ai_addrlen) != 0 && errno != EINPROGRESS))
        {
            CheckSocket(-1);
            return false;
        }
        return Repeat(POLLOUT, [this]
        {
            pollfd wait = { Socket, POLLOUT, 0 };
            if (poll(&wait, 1, 0) == 0)
                return Step::Again;
            // fails if connecting did. SO_ERROR would have a number that strerror takes for another error on the console
            char c;
            return CheckSocket(recv(Socket, &c, 1, MSG_PEEK)) == Step::Failed ? Step::Failed : Step::Done;
        });
    }

    bool StartSsl()
    {
        Result rc = sslCreateContext(&Context, SslVersion_TlsV12 | SslVersion_TlsV13);
        if (R_SUCCEEDED(rc))
            rc = sslContextCreateConnection(&Context, &Ssl);
        if (R_SUCCEEDED(rc))
            rc = sslConnectionSetOption(&Ssl, SslOptionType_DoNotCloseSocket, true);
        // with this option there is no new socket to close, which is ENOENT
        if (R_SUCCEEDED(rc) && socketSslConnectionSetSocketDescriptor(&Ssl, Socket) < 0 && errno != ENOENT)
            rc = socketGetLastResult();
        if (R_SUCCEEDED(rc))
            rc = sslConnectionSetHostName(&Ssl, To.Host.c_str(), To.Host.size());
        // the date isn't checked by default
        if (R_SUCCEEDED(rc))
            rc = sslConnectionSetVerifyOption(&Ssl, SslVerifyOption_PeerCa | SslVerifyOption_HostName | SslVerifyOption_DateCheck);
        if (R_SUCCEEDED(rc))
            rc = sslConnectionSetIoMode(&Ssl, SslIoMode_NonBlocking);
        if (CheckSsl(rc) != Step::Done)
            return false;
        if (Repeat(POLLIN, [&] { return CheckSsl(rc = sslConnectionDoHandshake(&Ssl, nullptr, nullptr, nullptr, 0)); }))
            return true;
        if (R_VALUE(rc) != SslBadCertificate)
            return false;

        rc = R_VALUE(sslConnectionGetVerifyCertError(&Ssl));
        if (rc == SslExpired)
            return Fail("The certificate of %s has expired, or the date of the console is wrong", To.Host.c_str());
        if (rc == SslWrongName)
            return Fail("The certificate of %s is for another server", To.Host.c_str());
        return Fail("The console doesn't trust the certificate of %s: 0x%x", To.Host.c_str(), rc);
    }

    bool Send(const std::string& text)
    {
        size_t sent = 0;
        return Repeat(POLLOUT, [&]
        {
            Step step;
            if (To.IsSecure)
            {
                u32 count = 0;
                step = CheckSsl(sslConnectionWrite(&Ssl, text.data() + sent, text.size() - sent, &count));
                sent += count;
            }
            else
            {
                const ssize_t count = send(Socket, text.data() + sent, text.size() - sent, 0);
                step = CheckSocket(count);
                sent += std::max<ssize_t>(count, 0);
            }
            return step == Step::Done && sent < text.size() ? Step::Again : step;
        });
    }

    // when the buffer is empty. it still is after the server closed the connection
    bool Receive()
    {
        Start = End = 0;
        return Repeat(POLLIN, [this]
        {
            if (To.IsSecure)
            {
                u32 count = 0;
                const Step step = CheckSsl(sslConnectionRead(&Ssl, Buffer, sizeof(Buffer), &count));
                End = count;
                return step;
            }
            const ssize_t count = recv(Socket, Buffer, sizeof(Buffer), 0);
            End = std::max<ssize_t>(count, 0);
            return CheckSocket(count);
        });
    }

    // ---- the answer. nothing in it can be trusted

    bool ReadLine(std::string* out)
    {
        out->clear();
        for (;;)
        {
            if (Start == End && !Receive())
                return false;
            if (Start == End)
                return FailEarly();
            if (HeadLeft-- == 0)
                return FailBad();
            const char c = Buffer[Start++];
            if (c == '\n')
                break;
            *out += c;
        }
        out->erase(out->find_last_not_of(" \t\r") + 1);
        return true;
    }

    bool ReadBody(size_t size)
    {
        while (size > 0)
        {
            if (Start == End && !Receive())
                return false;
            if (Start == End)
                return size == UntilEnd || FailEarly();
            const size_t count = std::min(size, End - Start);
            if (count > HttpDownload::MaxSize - Download->Body.size())
                return FailSize();
            Download->Body.append(Buffer + Start, count);
            Download->Received = Download->Body.size();
            Start += count;
            if (size != UntilEnd)
                size -= count;
        }
        return true;
    }

    // each chunk has a line with its size, the data and an empty line. the last one is only a 0
    bool ReadChunks()
    {
        for (;;)
        {
            HeadLeft = MaxHeadSize;
            std::string line;
            size_t size;
            if (!ReadLine(&line) || !ReadSize(line.substr(0, line.find_first_of("; ")), 16, &size))
                return false;
            if (size == 0)
                return true;
            if (!ReadBody(size) || !ReadLine(&line))
                return false;
            if (!line.empty())
                return FailBad();
        }
    }

    bool ReadSize(const std::string& text, int base, size_t* out)
    {
        char* end;
        *out = strtoull(text.c_str(), &end, base);
        if (!isxdigit((unsigned char)text[0]) || *end != 0)
            return FailBad();
        return *out <= HttpDownload::MaxSize || FailSize();
    }

    bool ReadAnswer(Answer* out)
    {
        *out = {};
        if (!ReadLine(&out->Status))
            return false;
        if (sscanf(out->Status.c_str(), "HTTP/1.%*1d %3d", &out->Code) != 1)
            return FailBad();
        out->Status.erase(0, strlen("HTTP/1.1 "));
        const struct { const char* Name; std::string* Value; } headers[] =
        {
            { "Location", &out->Location }, { "Content-Type", &out->Type }, { "Content-Length", &out->Length },
            { "Content-Encoding", &out->Encoding }, { "Transfer-Encoding", &out->Transfer },
        };
        for (std::string line;;)
        {
            if (!ReadLine(&line))
                return false;
            if (line.empty())
                return true;
            const size_t colon = std::min(line.find(':'), line.size());
            const size_t value = std::min(line.find_first_not_of(" \t", colon + 1), line.size());
            for (const auto& header : headers)
                if (strcasecmp(line.substr(0, colon).c_str(), header.Name) == 0)
                    *header.Value = line.substr(value);
        }
    }

    // redirect stays empty if this was the file
    bool Get(std::string* redirect)
    {
        if (!SetAddress(Download->Url) || !Connect())
            return false;
        // not 1.0, which some servers refuse. so the body can come in chunks
        if (!Send("GET " + To.Path + " HTTP/1.1\r\nHost: " + To.Server + "\r\nUser-Agent: nx2-imgui\r\nAccept: */*\r\n"
                  "Accept-Encoding: identity\r\nConnection: close\r\n\r\n"))
            return false;
        Answer answer;
        do
        {
            if (!ReadAnswer(&answer))
                return false;
        }
        while (answer.Code / 100 == 1); // the real one is still to come

        if (answer.Code / 100 == 3 && !answer.Location.empty())
        {
            *redirect = CompleteUrl(answer.Location);
            return !To.IsSecure || strncasecmp(redirect->c_str(), "https://", 8) == 0 ||
                Fail("%s sends us to an address that isn't secure", To.Host.c_str());
        }
        if (answer.Code / 100 != 2)
            return Fail("%s answered: %.100s", To.Host.c_str(), answer.Status.c_str());
        if (!answer.Encoding.empty() && strcasecmp(answer.Encoding.c_str(), "identity") != 0)
            return Fail("%s only has the file compressed", To.Host.c_str());
        Download->Type = answer.Type.substr(0, answer.Type.find(';'));
        if (!answer.Transfer.empty())
            return strcasecmp(answer.Transfer.c_str(), "chunked") == 0 ? ReadChunks() : FailBad();
        size_t size = 0;
        if (answer.Length.empty())
            return ReadBody(UntilEnd);
        if (!ReadSize(answer.Length, 10, &size))
            return false;
        Download->Size = size;
        return ReadBody(size);
    }
};

bool Http_Get(HttpDownload* download)
{
    for (int i = 0; i <= MaxRedirects; i++)
    {
        Connection connection = { download };
        std::string redirect;
        if (!connection.Get(&redirect))
            return false;
        if (redirect.empty())
            return true;
        download->Url = redirect;
    }
    download->Error = "The server sends us from one address to the next";
    return false;
}

void Http_Cancel(HttpDownload* download)
{
    download->IsCancelled = true;
    if (const u32 handle = download->Lookup)
        resolverCancel(handle);
}
