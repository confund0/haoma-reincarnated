
#pragma once

#include <QByteArrayView>
#include <QStringView>

#include <cstddef>
#include <optional>
#include <vector>

namespace haoma::desktop {

class SecretText {
   public:
    static constexpr std::size_t kPinBytes = 64;
    static constexpr std::size_t kPassphraseBytes = 1024;

    explicit SecretText(std::size_t capacity);
    ~SecretText();

    SecretText(const SecretText&) = delete;
    SecretText& operator=(const SecretText&) = delete;
    SecretText(SecretText&&) = delete;
    SecretText& operator=(SecretText&&) = delete;

    [[nodiscard]] bool Append(QStringView text);
    [[nodiscard]] bool Insert(std::size_t index, QStringView text);
    void RemoveLast();
    void RemoveAt(std::size_t index);
    void Clear();
    [[nodiscard]] bool CopyFrom(const SecretText& other);

    [[nodiscard]] std::size_t Size() const { return size_; }
    [[nodiscard]] bool IsEmpty() const { return size_ == 0; }
    [[nodiscard]] std::size_t CodePoints() const;
    [[nodiscard]] QByteArrayView View() const;

   private:
    [[nodiscard]] std::optional<std::size_t> ByteOffset(std::size_t index) const;
    [[nodiscard]] bool InsertAt(std::size_t at, QStringView text);

    std::vector<char> buffer_;
    std::size_t size_ = 0;
};

}  
