// Executable-only isolated CI fixture. It NEVER creates a recording and
// intentionally simulates just the pinned importer's commit output contract.
#include <iostream>
#include <unistd.h>
#include <string>

int main(int argc, char** argv)
{
    if (argc == 7 && std::string(argv[1]) == "import" &&
        std::string(argv[5]) == "--confirm-writes" &&
        std::string(argv[6]) == "--approve-video-reencode") {
        std::cerr << "MEDIA_IMPORT_ERROR=/private/fixture-source.mp4\n";
        return 76; // fixed missing-index diagnostic, no actual file writes
    }
    // Failure scenarios selected by the synthetic source name.
    if (argc == 6 && std::string(argv[4]).find("scenario-") != std::string::npos) {
        const std::string name = argv[4];
        if (name.find("silent") != std::string::npos) return 1;
        if (name.find("lock") != std::string::npos) {
            std::cerr << "MEDIA_IMPORT_STAGE=start\n"
                      << "MEDIA_IMPORT_LOCK_DETAIL=lock_present_denied\n"
                      << "private /secret/path\n";
            return 138;
        }
        std::cerr << "MEDIA_IMPORT_STAGE=start\nMEDIA_IMPORT_STAGE=remux\n";
        if (name.find("publishing") != std::string::npos) {
            std::cerr << "MEDIA_IMPORT_STAGE=publish\n";
            return 1;
        }
        // Far more than a pipe holds: the Agent must keep draining.
        for (int i = 0; i < 20000; ++i)
            std::cerr << "private /secret/path noise " << std::string(200, 'x') << "\n";
        std::cerr << "Unsupported channel layout\n";
        if (name.find("hang") != std::string::npos) ::sleep(60);
        return name.find("subtitle") != std::string::npos ? 107 : 1;
    }
    if (argc != 6 || std::string(argv[1]) != "import" ||
        std::string(argv[5]) != "--confirm-writes")
        return 2;
    std::cout << "IMPORT_STATUS=COMMITTED\n"
              << "RECORDING=\"" << argv[3]
              << "/Media/2026-10-21.18.00.00-0.rec\"\n"
              << "SOURCE_PRESERVED=YES\n";
    return 0;
}
