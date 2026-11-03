#include "LobbyUploads.h"

#include <algorithm>
#include <utility>
#include <vector>

#include <openssl/evp.h>

namespace Archipelia::Lobby {

namespace {
constexpr size_t kHashBlock = 262144; // the digest is fed in blocks, a world can be 64 MiB
}

std::string Sha256Hex(const void* data, size_t length) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digestLength = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx == nullptr) {
        return {};
    }
    bool ok = EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1;
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (size_t done = 0; ok && done < length; done += kHashBlock) {
        ok = EVP_DigestUpdate(ctx, bytes + done, std::min(kHashBlock, length - done)) == 1;
    }
    ok = ok && EVP_DigestFinal_ex(ctx, digest, &digestLength) == 1;
    EVP_MD_CTX_free(ctx);
    if (!ok) {
        return {};
    }
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(digestLength * 2);
    for (unsigned int i = 0; i < digestLength; ++i) {
        out.push_back(kHex[digest[i] >> 4]);
        out.push_back(kHex[digest[i] & 0x0f]);
    }
    return out;
}

std::string Base64Encode(const void* data, size_t length) {
    std::vector<unsigned char> buffer(4 * ((length + 2) / 3) + 1); // EVP_EncodeBlock adds a terminating NUL
    const int written =
        EVP_EncodeBlock(buffer.data(), static_cast<const unsigned char*>(data), static_cast<int>(length));
    return std::string(reinterpret_cast<const char*>(buffer.data()), static_cast<size_t>(std::max(written, 0)));
}

UploadFile MakeUploadFile(UploadKind kind, std::string bytes) {
    UploadFile file;
    file.kind = kind;
    file.size = static_cast<int64_t>(bytes.size());
    file.sha256 = Sha256Hex(bytes.data(), bytes.size());
    file.bytes = std::make_shared<const std::string>(std::move(bytes));
    return file;
}

std::optional<int64_t> ResumeOffset(const UploadFile& file, int64_t serverOffset) {
    if (serverOffset < 0 || serverOffset > file.size) {
        return std::nullopt;
    }
    return serverOffset;
}

ChunkCursor::ChunkCursor(UploadFile file, int64_t offset, int64_t chunkBytes)
    : mFile(std::move(file)), mOffset(std::max<int64_t>(offset, 0)), mChunkBytes(std::max<int64_t>(chunkBytes, 1)) {}

nlohmann::json ChunkCursor::Next() {
    const int64_t length = std::min(mChunkBytes, mFile.size - mOffset);
    const int64_t at = mOffset;
    mOffset += length;
    return EncodeUploadChunk(mFile.sha256, at, Base64Encode(mFile.bytes->data() + at, static_cast<size_t>(length)));
}

} // namespace Archipelia::Lobby
