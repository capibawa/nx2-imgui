// reads a file with cheat codes for atmosphère
#pragma once
#include <string>
#include <switch.h>
#include <vector>

struct CodeCheat
{
    std::string      Name;
    std::vector<u32> Words;
    bool             IsMaster; // the others need it, so it runs with each of them
    bool             IsValid;
};

// without those that have no codes, some files have titles and credits like that
std::vector<CodeCheat> CodeFile_Parse(const std::string& text);
