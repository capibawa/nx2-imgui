#pragma once

// writes the log to /logs/<name>.log on a thread of its own, as hooks can't wait for the sd card. replaces the last one.
// it has to be open already
void LogFile_Start();
