#pragma once

// What the two pretend rigs have in common: a certificate for this computer's own address, trusted
// for as long as the test runs, and a clip cut into pictures.

#include <QFile>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QString>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509v3.h>

#include <vector>

inline std::pair<EVP_PKEY*, X509*> identity()
{
    auto* key = EVP_EC_gen("P-256");
    auto* x = X509_new();
    X509_set_version(x, 2);
    ASN1_INTEGER_set(X509_get_serialNumber(x), 7);
    X509_gmtime_adj(X509_getm_notBefore(x), -3600);
    X509_gmtime_adj(X509_getm_notAfter(x), 86400);
    X509_set_pubkey(x, key);
    auto* name = X509_NAME_new();
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("rig"), -1, -1, 0);
    X509_set_subject_name(x, name);
    X509_set_issuer_name(x, name);
    X509_NAME_free(name);
    for (auto [nid, value] : {std::pair{NID_subject_alt_name, "IP:127.0.0.1,IP:198.51.100.7"}, std::pair{NID_basic_constraints, "critical,CA:TRUE"}}) {
        auto* e = X509V3_EXT_conf_nid(nullptr, nullptr, nid, value);
        X509_add_ext(x, e, -1);
        X509_EXTENSION_free(e);
    }
    X509_sign(x, key, EVP_sha256());
    return {key, x};
}

// Writes both to a folder and has every connection of this process trust them.
inline void trustIdentity(const QString& folder)
{
    const auto [k, x] = identity();
    FILE* f = fopen(qPrintable(folder + QStringLiteral("/key.pem")), "w");
    PEM_write_PrivateKey(f, k, nullptr, nullptr, 0, nullptr, nullptr);
    fclose(f);
    f = fopen(qPrintable(folder + QStringLiteral("/cert.pem")), "w");
    PEM_write_X509(f, x);
    fclose(f);
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.addCaCertificates(QSslCertificate::fromPath(folder + QStringLiteral("/cert.pem")));
    QSslConfiguration::setDefaultConfiguration(tls);
}

inline std::vector<QByteArray> picturesOf(const QByteArray& clip)
{
    std::vector<QByteArray> pictures;
    // Each picture begins with a delimiter, which HEVC has as well.
    QByteArray divider("\0\0\0\1\x09", 5);
    if (!clip.contains(divider)) divider = QByteArray("\0\0\0\1\x46\1", 6);
    for (qsizetype at = clip.indexOf(divider); at >= 0;) {
        const auto next = clip.indexOf(divider, at + 5);
        pictures.push_back(clip.mid(at, next < 0 ? -1 : next - at));
        at = next;
    }
    return pictures;
}
