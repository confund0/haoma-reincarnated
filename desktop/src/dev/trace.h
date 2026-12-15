
#pragma once

#ifndef HAOMA_DEBUG_TRACE
#error "the self-destruct trace is for Debug builds only"
#endif

namespace haoma::desktop::dev {

void TraceSelfDestruct(bool logCleared);

}  
