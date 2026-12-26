// reads and saves text files on the sd card. copy it into your app, it only needs libounce
#pragma once
#include <switch.h>
#include <algorithm>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string>
#include <string.h>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

static inline std::string GetFileError(Result rc)
{
    if (rc == MAKERESULT(2, 39))
        return "the SD card is full";
    char text[16];
    snprintf(text, sizeof(text), "0x%x", rc);
    return text;
}

// libounce only has names for a few errors of the card, EIO is for all others
static inline std::string GetLastFileError() { return errno == EIO ? GetFileError(fsdevGetLastResult()) : strerror(errno); }

static inline std::string CommitSdCard()
{
    const Result rc = fsdevCommitDevice("sdmc");
    return R_SUCCEEDED(rc) ? "" : GetFileError(rc);
}

static constexpr std::string_view UnsavedEnd = ".unsaved"; // of the file that saving writes first

// returns what went wrong, or nothing. the old or the new text is always complete on the card, also if the console is turned off
// in the middle. renaming can't replace a file there, so the old one has to be deleted first
static inline std::string SaveTextFile(const std::string& path, const std::string& text)
{
    const std::string unsaved = path + std::string(UnsavedEnd);
    struct stat info;
    // if the last time stopped after deleting, this is the only copy
    if (stat(path.c_str(), &info) != 0 && rename(unsaved.c_str(), path.c_str()) != 0 && errno != ENOENT)
        return GetLastFileError();
    const int file = open(unsaved.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (file < 0)
        return GetLastFileError();
    const bool is_written = write(file, text.data(), text.size()) == (ssize_t)text.size() && fsync(file) == 0;
    std::string error = is_written ? "" : GetLastFileError();
    close(file);
    if (is_written)
        error = CommitSdCard();
    if (!error.empty())
    {
        remove(unsaved.c_str());
        return error;
    }
    if ((remove(path.c_str()) != 0 && errno != ENOENT) || rename(unsaved.c_str(), path.c_str()) != 0)
        return GetLastFileError();
    return CommitSdCard();
}

// if saving stopped before the new file got its name, it gets it now, and the path changes. this fails while the old file is there
static inline void RestoreTextFile(std::string* path)
{
    const size_t end = path->size() - std::min(path->size(), UnsavedEnd.size());
    if (path->substr(end) == UnsavedEnd && rename(path->c_str(), path->substr(0, end).c_str()) == 0)
        path->resize(end);
}

// returns what went wrong, or nothing
static inline std::string ReadTextFile(const std::string& path, off_t max_size, std::string* out)
{
    struct stat info;
    if (stat(path.c_str(), &info) != 0)
        return GetLastFileError();
    if (info.st_size > max_size)
        return "it's too large";
    const int file = open(path.c_str(), O_RDONLY);
    if (file < 0)
        return GetLastFileError();
    std::string text(info.st_size, 0);
    const ssize_t size = read(file, text.data(), text.size());
    close(file);
    if (size != info.st_size) // or saving would lose the rest
        return GetLastFileError();
    if (text.find('\0') != std::string::npos || utf8_to_utf16(nullptr, (const uint8_t*)text.c_str(), 0) < 0)
        return "it isn't text in UTF-8";
    *out = std::move(text);
    return "";
}
