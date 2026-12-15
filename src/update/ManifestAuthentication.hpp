#pragma once
#include <QByteArray>
#include <openssl/evp.h>
#include <memory>

namespace desktop {
// Verify exact downloaded manifest bytes before JSON parsing.
// The trusted public key must come from the application, never the manifest.
inline bool authenticateManifest(const QByteArray& manifest,
                                 const QByteArray& signature,
                                 const QByteArray& trustedPublicKey) {
    if (manifest.isEmpty() || manifest.size() > 1048576 ||
        signature.size() != 64 || trustedPublicKey.size() != 32 ||
        trustedPublicKey == QByteArray(32, '\0') ||
        signature == QByteArray(64, '\0'))
        return false;
    using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    using Context = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
    Key key(EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr,
        reinterpret_cast<const unsigned char*>(trustedPublicKey.constData()),
        static_cast<size_t>(trustedPublicKey.size())), EVP_PKEY_free);
    Context context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!key || !context ||
        EVP_DigestVerifyInit(context.get(), nullptr, nullptr, nullptr, key.get()) != 1)
        return false;
    return EVP_DigestVerify(context.get(),
        reinterpret_cast<const unsigned char*>(signature.constData()),
        static_cast<size_t>(signature.size()),
        reinterpret_cast<const unsigned char*>(manifest.constData()),
        static_cast<size_t>(manifest.size())) == 1;
}
}
