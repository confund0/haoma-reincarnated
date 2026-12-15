
#include "src/dev/trace.h"

#include <windows.h>

namespace haoma::desktop::dev {

void TraceSelfDestruct(bool logCleared) {
    OutputDebugStringW(logCleared ? L"haoma-notes: self-destruct log=cleared\n"
                                  : L"haoma-notes: self-destruct log=failed\n");
}

}  
