#pragma once

#include <openssl/evp.h>

#include <string>

// Opt-in equality proof between one public Recording and the backend-native
// recording a local VDR integration already knows. Detail and compact
// collection projections must use this one implementation. It is not a
// credential, a public identity or an authorization for playback or deletion.
// Returns an empty string if the digest cannot be computed.
inline std::string publicRecordingNativeMatchProof(
    const std::string& backendId,
    const std::string& recordingId,
    const std::string& backendNativeId)
{
    const std::string input = "suiteosd-native-match/1\n" +
        backendId + "\n" + recordingId + "\n" + backendNativeId;
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if (EVP_Digest(input.data(), input.size(), digest, &length,
                   EVP_sha256(), nullptr) != 1 || length != 32U)
        return {};
    static constexpr char hex[] = "0123456789abcdef";
    std::string proof;
    proof.reserve(64U);
    for (unsigned int i = 0; i < length; ++i)
    {
        proof.push_back(hex[digest[i] >> 4U]);
        proof.push_back(hex[digest[i] & 15U]);
    }
    return proof;
}
