
#include "src/core/secret_text.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <optional>

namespace haoma::desktop {
namespace {

constexpr char16_t kHighFirst = 0xD800;
constexpr char16_t kHighLast = 0xDBFF;
constexpr char16_t kLowFirst = 0xDC00;
constexpr char16_t kLowLast = 0xDFFF;
constexpr char32_t kPlaneOne = 0x10000;
constexpr int kSurrogateBits = 10;
constexpr char32_t kOneByteEnd = 0x80;
constexpr char32_t kTwoByteEnd = 0x800;
constexpr char32_t kThreeByteEnd = 0x10000;
constexpr int kContinuationBits = 6;
constexpr unsigned kContinuationMask = 0x3F;
constexpr unsigned kContinuationMark = 0x80;
constexpr unsigned kContinuationTest = 0xC0;
constexpr unsigned kTwoByteLead = 0xC0;
constexpr unsigned kThreeByteLead = 0xE0;
constexpr unsigned kFourByteLead = 0xF0;
constexpr std::size_t kMaxEncoded = 4;

std::optional<char32_t> NextCodePoint(QStringView text, qsizetype& i) {
    const char16_t unit = text[i].unicode();
    if (unit >= kLowFirst && unit <= kLowLast) {
        return std::nullopt;
    }
    if (unit < kHighFirst || unit > kHighLast) {
        ++i;
        return unit;
    }
    if (i + 1 >= text.size()) {
        return std::nullopt;
    }
    const char16_t low = text[i + 1].unicode();
    if (low < kLowFirst || low > kLowLast) {
        return std::nullopt;
    }
    i += 2;
    return kPlaneOne + ((static_cast<char32_t>(unit - kHighFirst) << kSurrogateBits) | (low - kLowFirst));
}

std::size_t EncodedLength(char32_t code) {
    if (code < kOneByteEnd) {
        return 1;
    }
    if (code < kTwoByteEnd) {
        return 2;
    }
    return code < kThreeByteEnd ? 3 : kMaxEncoded;
}

char Continuation(char32_t code, int shift) {
    return static_cast<char>(kContinuationMark | ((code >> shift) & kContinuationMask));
}

void Encode(char32_t code, char* out) {
    const std::size_t length = EncodedLength(code);
    if (length == 1) {
        *out = static_cast<char>(code);
        return;
    }
    const unsigned lead = length == 2 ? kTwoByteLead : (length == 3 ? kThreeByteLead : kFourByteLead);
    const int leadShift = kContinuationBits * static_cast<int>(length - 1);
    *out = static_cast<char>(lead | (code >> leadShift));
    for (std::size_t n = 1; n < length; ++n) {
        *std::next(out, static_cast<std::ptrdiff_t>(n)) =
            Continuation(code, kContinuationBits * static_cast<int>(length - 1 - n));
    }
}

bool IsContinuation(char byte) {
    return (static_cast<unsigned char>(byte) & kContinuationTest) == kContinuationMark;
}

}  

SecretText::SecretText(std::size_t capacity) : buffer_(capacity, '\0') {}

SecretText::~SecretText() {
    if (!buffer_.empty()) {
        ::explicit_bzero(buffer_.data(), buffer_.size());
    }
}

bool SecretText::Append(QStringView text) {
    return InsertAt(size_, text);
}

bool SecretText::Insert(std::size_t index, QStringView text) {
    const std::optional<std::size_t> at = ByteOffset(index);
    return at && InsertAt(*at, text);
}

bool SecretText::InsertAt(std::size_t at, QStringView text) {
    std::size_t needed = 0;
    for (qsizetype i = 0; i < text.size();) {
        const std::optional<char32_t> code = NextCodePoint(text, i);
        if (!code) {
            return false;
        }
        needed += EncodedLength(*code);
    }
    if (needed > buffer_.size() - size_) {
        return false;
    }
    char* const gap = std::next(buffer_.data(), static_cast<std::ptrdiff_t>(at));
    std::memmove(std::next(gap, static_cast<std::ptrdiff_t>(needed)), gap, size_ - at);
    for (qsizetype i = 0; i < text.size();) {
        const char32_t code = NextCodePoint(text, i).value_or(0);
        Encode(code, std::next(buffer_.data(), static_cast<std::ptrdiff_t>(at)));
        at += EncodedLength(code);
    }
    size_ += needed;
    return true;
}

void SecretText::RemoveLast() {
    if (size_ == 0) {
        return;
    }
    std::size_t start = size_ - 1;
    while (start > 0 && IsContinuation(buffer_.at(start))) {
        --start;
    }
    ::explicit_bzero(std::next(buffer_.data(), static_cast<std::ptrdiff_t>(start)), size_ - start);
    size_ = start;
}

void SecretText::RemoveAt(std::size_t index) {
    const std::optional<std::size_t> start = ByteOffset(index);
    if (!start || *start == size_) {
        return;
    }
    std::size_t end = *start + 1;
    while (end < size_ && IsContinuation(buffer_.at(end))) {
        ++end;
    }
    const std::size_t length = end - *start;
    char* const data = buffer_.data();
    std::memmove(std::next(data, static_cast<std::ptrdiff_t>(*start)), std::next(data, static_cast<std::ptrdiff_t>(end)),
                 size_ - end);
    size_ -= length;
    ::explicit_bzero(std::next(data, static_cast<std::ptrdiff_t>(size_)), length);
}

std::size_t SecretText::CodePoints() const {
    return static_cast<std::size_t>(std::count_if(buffer_.begin(), std::next(buffer_.begin(), static_cast<std::ptrdiff_t>(size_)),
                                                  [](char byte) { return !IsContinuation(byte); }));
}

std::optional<std::size_t> SecretText::ByteOffset(std::size_t index) const {
    std::size_t seen = 0;
    for (std::size_t at = 0; at < size_; ++at) {
        if (IsContinuation(buffer_.at(at))) {
            continue;
        }
        if (seen == index) {
            return at;
        }
        ++seen;
    }
    if (seen == index) {
        return size_;
    }
    return std::nullopt;
}

void SecretText::Clear() {
    if (size_ > 0) {
        ::explicit_bzero(buffer_.data(), size_);
    }
    size_ = 0;
}

bool SecretText::CopyFrom(const SecretText& other) {
    Clear();
    if (other.size_ > buffer_.size()) {
        return false;
    }
    std::copy_n(other.buffer_.begin(), other.size_, buffer_.begin());
    size_ = other.size_;
    return true;
}

QByteArrayView SecretText::View() const { return {buffer_.data(), static_cast<qsizetype>(size_)}; }

}  
