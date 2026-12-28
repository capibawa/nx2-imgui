// letters with accents. the keyboard shows them above a letter while it's held, and a search finds them by it.
// each takes two bytes of text
#pragma once

namespace Theme::Detail
{
inline constexpr struct { char16_t Letter; const char16_t* Accents; } AccentKeys[] =
{
    { 'a', u"áàâäãåæąăā" }, { 'A', u"ÁÀÂÄÃÅÆĄĂĀ" },
    { 'c', u"çćčċ" },       { 'C', u"ÇĆČĊ" },
    { 'd', u"ďđð" },        { 'D', u"ĎĐÐ" },
    { 'e', u"éèêëęěėē" },   { 'E', u"ÉÈÊËĘĚĖĒ" },
    { 'g', u"ğģġ" },        { 'G', u"ĞĢĠ" },
    { 'h', u"ħ" },          { 'H', u"Ħ" },
    { 'i', u"íìîïįīı" },    { 'I', u"ÍÌÎÏĮĪİ" },
    { 'k', u"ķ" },          { 'K', u"Ķ" },
    { 'l', u"łľĺļ" },       { 'L', u"ŁĽĹĻ" },
    { 'n', u"ñńňņ" },       { 'N', u"ÑŃŇŅ" },
    { 'o', u"óòôöõøœőō" },  { 'O', u"ÓÒÔÖÕØŒŐŌ" },
    { 'r', u"řŕ" },         { 'R', u"ŘŔ" },
    { 's', u"ßśšşș" },      { 'S', u"ŚŠŞȘ" },
    { 't', u"ťțþ" },        { 'T', u"ŤȚÞ" },
    { 'u', u"úùûüůűųū" },   { 'U', u"ÚÙÛÜŮŰŲŪ" },
    { 'w', u"ŵ" },          { 'W', u"Ŵ" },
    { 'y', u"ýÿŷ" },        { 'Y', u"ÝŸŶ" },
    { 'z', u"żźž" },        { 'Z', u"ŻŹŽ" },
};
}
