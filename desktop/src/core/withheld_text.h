
#pragma once

namespace haoma::desktop::log {

class WithheldText final {
   public:
    WithheldText();
    ~WithheldText();
    WithheldText(const WithheldText&) = delete;
    WithheldText& operator=(const WithheldText&) = delete;
    WithheldText(WithheldText&&) = delete;
    WithheldText& operator=(WithheldText&&) = delete;
};

[[nodiscard]] bool TextWithheld();

}  
