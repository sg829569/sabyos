// Verify the sabyOS stable and beta update feeds (C++17, no Python).
#include "common.h"

#include <iostream>

using namespace sbt;

int main(int argc, char **argv) {
    if (argc > 1) {
        std::string a = argv[1];
        if (a == "--help" || a == "-h") {
            std::cout << "Usage: tools/verify-update-feed\n";
            return 0;
        }
        std::cerr << "Usage: tools/verify-update-feed\n";
        return 2;
    }
    const std::string root = findRoot();
    std::string releaseVersion, releaseCodename;
    if (!readReleaseInfo(root, releaseVersion, releaseCodename)) {
        std::cerr << "Cannot read SABYOS_VERSION from overlay/etc/sabyos-release\n";
        return 1;
    }
    int bad = 0;
    const std::vector<std::string> expectedOverlay = collectOverlayFiles(root);

    for (const std::string &channel : {"stable", "beta"}) {
        const std::string manifestPath = root + "/updates/" + channel + "/manifest.json";
        if (!isRegular(manifestPath)) {
            std::cout << "Missing " << manifestPath << "\n";
            bad = 1;
            continue;
        }
        Manifest m;
        std::string err;
        if (!loadManifest(manifestPath, m, err)) {
            std::cout << "Bad JSON in " << manifestPath << ": " << err << "\n";
            bad = 1;
            continue;
        }
        if (!m.version.empty() && m.version != releaseVersion) {
            std::cout << "Version mismatch in " << channel << " manifest: " << m.version
                      << " (sabyos-release " << releaseVersion << ")\n";
            bad = 1;
        }
        std::map<std::string, const FeedEntry *> files;
        for (const FeedEntry &e : m.files) {
            if (e.path.empty()) continue;
            if (files.count(e.path)) {
                std::cout << "Duplicate path in " << channel << " manifest: " << e.path << "\n";
                bad = 1;
            }
            files[e.path] = &e;
        }
        const std::string filesDir = root + "/updates/" + channel + "/files";
        const std::string overlayDir = root + "/overlay";
        for (const auto &kv : files) {
            const std::string &rel = kv.first;
            const FeedEntry &e = *kv.second;
            if (!rel.empty() && rel[0] == '/') {
                std::cout << "Bad path in " << channel << " manifest: " << rel << "\n";
                bad = 1;
                continue;
            }
            bool dotdot = false;
            size_t pos = 0;
            while (pos <= rel.size()) {
                size_t slash = rel.find('/', pos);
                if (slash == std::string::npos) slash = rel.size();
                if (rel.substr(pos, slash - pos) == "..") dotdot = true;
                if (slash == rel.size()) break;
                pos = slash + 1;
            }
            if (dotdot) {
                std::cout << "Bad path in " << channel << " manifest: " << rel << "\n";
                bad = 1;
                continue;
            }
            const std::string fp = filesDir + "/" + rel;
            const std::string overlayFp = overlayDir + "/" + rel;
            if (!isRegular(fp)) {
                std::cout << "Missing " << channel << " feed file: " << rel << "\n";
                bad = 1;
                continue;
            }
            std::string digest;
            try {
                digest = sha256File(fp);
            } catch (const std::exception &ex) {
                std::cout << "Cannot read " << channel << " feed file: " << rel << " (" << ex.what() << ")\n";
                bad = 1;
                continue;
            }
            if (digest != e.sha256) {
                std::cout << "Hash mismatch: " << channel << "/" << rel << "\n";
                bad = 1;
            }
            if (!isRegular(overlayFp)) {
                std::cout << "Feed file has no overlay source: " << channel << "/" << rel << "\n";
                bad = 1;
            } else {
                try {
                    if (sha256File(overlayFp) != digest) {
                        std::cout << "Overlay differs from feed: " << channel << "/" << rel << "\n";
                        bad = 1;
                    }
                    struct stat st;
                    if (::stat(overlayFp.c_str(), &st) == 0) {
                        std::string expectMode = modeString(st.st_mode & 0777);
                        if (!e.mode.empty() && e.mode != expectMode) {
                            std::cout << "Mode mismatch: " << channel << "/" << rel
                                      << " (manifest " << e.mode << ", overlay " << expectMode << ")\n";
                            bad = 1;
                        }
                    }
                } catch (const std::exception &ex) {
                    std::cout << "Cannot read overlay file: " << rel << " (" << ex.what() << ")\n";
                    bad = 1;
                }
            }
        }
        std::vector<std::string> feedFiles;
        walkAllFiles("", filesDir, feedFiles);
        for (const std::string &rel : feedFiles) {
            if (!files.count(rel)) {
                std::cout << "Extra " << channel << " feed file not in manifest: " << rel << "\n";
                bad = 1;
            }
        }
        for (const std::string &rel : expectedOverlay) {
            if (!files.count(rel)) {
                std::cout << "Overlay file not in " << channel << " manifest: " << rel << "\n";
                bad = 1;
            }
        }
        for (const std::string &rel : expectedOverlay) {
            if (endsWith(rel, ".pyc") || rel.find("__pycache__") != std::string::npos) {
                std::cout << "Python cache file in overlay: " << rel << "\n";
                bad = 1;
            }
        }
        for (const std::string &rel : feedFiles) {
            if (endsWith(rel, ".pyc") || rel.find("__pycache__") != std::string::npos) {
                std::cout << "Python cache file in " << channel << " feed: " << rel << "\n";
                bad = 1;
            }
        }
        std::cout << channel << ": " << files.size() << " files checked\n";
    }
    return bad ? 1 : 0;
}
