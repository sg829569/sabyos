// Build the sabyOS update feeds (stable and beta) from overlay/ (C++17).
// Usage: tools/build-update-feed [--notes-file FILE] [--released DATE]
#include "common.h"

#include <ctime>
#include <iostream>

using namespace sbt;

static std::string defaultNotes(const std::string &root) {
    std::string base;
    if (!readFileBool(root + "/tools/release-feed-notes.txt", base))
        throw std::runtime_error("tools/release-feed-notes.txt is missing");
    return trim(base);
}

static std::string defaultReleased(const std::string &root) {
    std::string text;
    if (readFileBool(root + "/tools/release-feed-released.txt", text)) {
        std::string d = trim(text);
        if (!d.empty()) return d;
    }
    return "2027-01-01";
}

static size_t buildChannel(const std::string &root, const std::string &channel,
                           const std::vector<std::string> &files, const std::string &version,
                           const std::string &codename, const std::string &released,
                           const std::string &notes) {
    const std::string overlay = root + "/overlay";
    const std::string outDir = root + "/updates/" + channel;
    const std::string filesDir = outDir + "/files";
    const std::string manifestPath = outDir + "/manifest.json";

    removeTree(filesDir);
    mkdirs(filesDir);
    std::vector<FeedEntry> entries;
    entries.reserve(files.size());
    for (const std::string &rel : files) {
        const std::string src = overlay + "/" + rel;
        const std::string dst = filesDir + "/" + rel;
        mkdirs(dirName(dst));
        struct stat st;
        if (::stat(src.c_str(), &st) != 0)
            throw std::runtime_error("cannot stat " + src);
        const bool exec = ::access(src.c_str(), X_OK) == 0;
        const mode_t mode = exec ? 0755 : 0644;
        copyFileBytes(src, dst, mode);
        FeedEntry e;
        e.path = rel;
        e.url = "files/" + rel;
        e.sha256 = sha256File(dst);
        e.mode = modeString(mode);
        entries.push_back(e);
    }
    Manifest m;
    m.version = version;
    m.channel = channel;
    m.codename = codename;
    m.released = released;
    m.notes = notes;
    m.files = entries;
    writeFile(manifestPath, renderManifest(m), 0644);
    return entries.size();
}

int main(int argc, char **argv) {
    std::string notesFile;
    std::string released;
    bool haveReleased = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--help" || a == "-h") {
            std::cout << "Usage: tools/build-update-feed [--notes-file FILE] [--released DATE]\n";
            return 0;
        } else if (a == "--notes-file") {
            if (i + 1 >= argc) {
                std::cerr << "--notes-file needs a file name\n";
                return 1;
            }
            notesFile = argv[++i];
        } else if (a == "--released") {
            if (i + 1 >= argc) {
                std::cerr << "--released needs a date\n";
                return 1;
            }
            released = argv[++i];
            haveReleased = true;
        } else {
            std::cerr << "Unknown option: " << a << "\n";
            return 1;
        }
    }
    try {
        const std::string root = findRoot();
        std::string version, codename;
        if (!readReleaseInfo(root, version, codename))
            throw std::runtime_error("cannot read SABYOS_VERSION from overlay/etc/sabyos-release");
        if (codename.empty()) codename = "Green Bloom";
        std::string notes = notesFile.empty() ? defaultNotes(root) : trim(readFile(notesFile));
        std::string rel = haveReleased ? released : defaultReleased(root);
        if (!haveReleased) {
            if (const char *env = std::getenv("SABYOS_RELEASED")) {
                std::string e = trim(env);
                if (!e.empty()) rel = e;
            }
        }
        const std::vector<std::string> files = collectOverlayFiles(root);
        for (const std::string &channel : {"stable", "beta"}) {
            size_t n = buildChannel(root, channel, files, version, codename, rel, notes);
            std::cout << channel << ": " << n << " files\n";
        }
        return 0;
    } catch (const std::exception &ex) {
        std::cerr << "build-update-feed: " << ex.what() << "\n";
        return 1;
    }
}
