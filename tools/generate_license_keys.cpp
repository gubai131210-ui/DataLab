#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>

extern "C" {
#include "monocypher.h"
}

namespace {

bool file_exists(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return in.good();
}

void write_bytes_file(const std::string& path, const std::uint8_t* data, std::size_t size)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
}

bool update_public_key_header(const std::uint8_t public_key[32], const std::string& header_path)
{
    std::ofstream out(header_path, std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "#pragma once\n\n";
    out << "// Stable signing public key — keep unchanged across application releases.\n";
    out << "// Regenerating invalidates all previously issued license codes.\n\n";
    out << "#include \"domain/license/license_types.h\"\n\n";
    out << "#include <cstddef>\n";
    out << "#include <cstdint>\n\n";
    out << "namespace datalab::domain::license {\n\n";
    out << "inline constexpr std::uint8_t kLicensePublicKey[kEd25519PublicKeySize] = {\n    ";
    for (int i = 0; i < 32; ++i) {
        out << "0x" << std::hex << std::setw(2) << std::setfill('0')
            << static_cast<int>(public_key[i]);
        if (i + 1 < 32) {
            out << ", ";
        }
        if ((i + 1) % 8 == 0 && i + 1 < 32) {
            out << "\n    ";
        }
    }
    out << "\n};\n\n}  // namespace datalab::domain::license\n";
    return true;
}

}  // namespace

int main(int argc, char* argv[])
{
    bool force = false;
    std::string repo_root = ".";
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--force") {
            force = true;
        } else {
            repo_root = arg;
        }
    }

    const std::string private_path = repo_root + "/tools/license_admin/license_private.key";
    const std::string public_header =
        repo_root + "/src/domain/license/license_public_key.h";

    if (!force && file_exists(private_path)) {
        std::cout << "Private key already exists: " << private_path << "\n";
        std::cout << "Pass --force to regenerate (this invalidates all existing licenses).\n";
        return 0;
    }

    std::uint8_t public_key[32];
    std::uint8_t private_key[64];
    std::uint8_t seed[32];
    std::random_device random;
    for (int i = 0; i < 32; ++i) {
        seed[i] = static_cast<std::uint8_t>(random());
    }
    crypto_eddsa_key_pair(private_key, public_key, seed);
    crypto_wipe(seed, sizeof(seed));

    write_bytes_file(private_path, private_key, 64);
    if (!update_public_key_header(public_key, public_header)) {
        std::cerr << "Failed to update public key header.\n";
        return 1;
    }

    std::cout << "Generated:\n  " << private_path << "\n  " << public_header << "\n";
    return 0;
}
