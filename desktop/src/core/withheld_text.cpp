#include "src/core/withheld_text.h"

namespace haoma::desktop::log {
namespace {

thread_local int tWithheld = 0;

}  

WithheldText::WithheldText() { ++tWithheld; }

WithheldText::~WithheldText() { --tWithheld; }

bool TextWithheld() { return tWithheld > 0; }

}  
