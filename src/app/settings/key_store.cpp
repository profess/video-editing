#include "app/settings/key_store.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace editor {
namespace {

struct Release {
  void operator()(const void* object) const {
    if (object) CFRelease(object);
  }
};
using Dictionary = std::unique_ptr<std::remove_pointer_t<CFMutableDictionaryRef>, Release>;
using Data = std::unique_ptr<const std::remove_pointer_t<CFDataRef>, Release>;

/// Names our entry in the Keychain.
Dictionary query() {
  Dictionary result(CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                              &kCFTypeDictionaryValueCallBacks));
  CFDictionarySetValue(result.get(), kSecClass, kSecClassGenericPassword);
  CFDictionarySetValue(result.get(), kSecAttrService, CFSTR("Video Editor"));
  CFDictionarySetValue(result.get(), kSecAttrAccount, CFSTR("model API key"));
  return result;
}

class Keychain : public KeyStore {
 public:
  bool has_key() const override {
    return SecItemCopyMatching(query().get(), nullptr) == errSecSuccess;
  }

  std::optional<std::string> key() const override {
    const Dictionary wanted = query();
    CFDictionarySetValue(wanted.get(), kSecReturnData, kCFBooleanTrue);
    CFTypeRef found = nullptr;
    if (SecItemCopyMatching(wanted.get(), &found) != errSecSuccess) return std::nullopt;
    const Data data(static_cast<CFDataRef>(found));
    return std::string(reinterpret_cast<const char*>(CFDataGetBytePtr(data.get())),
                       static_cast<std::size_t>(CFDataGetLength(data.get())));
  }

  bool set_key(const std::string& key) override {
    const Dictionary entry = query();
    const OSStatus removed = SecItemDelete(entry.get());
    if (removed != errSecSuccess && removed != errSecItemNotFound) return false;
    if (key.empty()) return true;
    const Data data(CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(key.data()),
                                 static_cast<CFIndex>(key.size())));
    CFDictionarySetValue(entry.get(), kSecValueData, data.get());
    return SecItemAdd(entry.get(), nullptr) == errSecSuccess;
  }
};

}  // namespace

std::unique_ptr<KeyStore> keychain() { return std::make_unique<Keychain>(); }

}  // namespace editor
