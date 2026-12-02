// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/desktop_entry.h"
#include "base/signal.h"
#include "base/thread_pool.h"

namespace cutefish::base {
class ApplicationRegistry;
class EventLoop;
}

namespace spotlight {

struct AppResult
{
    std::shared_ptr<const cutefish::base::DesktopEntry> entry;
    std::string name;
    std::string subtitle;
    std::string iconName;
    int score = 0;
};

struct FileResult
{
    std::string name;
    std::string path;
    std::string displayDir;
    std::string iconName;
    bool isDir = false;
    int score = 0;
};

struct SearchResults
{
    std::vector<AppResult> apps;
    std::vector<FileResult> files;

    bool empty() const { return apps.empty() && files.empty(); }
};

struct IndexedFile
{
    std::string name;
    std::string foldedName;
    std::string path;
    std::string foldedPath;
    std::string displayDir;
    bool isDir = false;
    int depth = 0;
    int64_t mtime = 0;
};

// Pure text normalization and scoring helpers (also exposed for unit tests).
std::string foldForSearch(std::string_view utf8);
std::vector<std::string> splitSearchWords(std::string_view foldedQuery);

std::vector<AppResult> searchApplications(
    const std::vector<std::shared_ptr<const cutefish::base::DesktopEntry>>& entries,
    std::string_view query,
    size_t maxResults = 6);

std::vector<FileResult> searchIndexedFiles(
    const std::vector<IndexedFile>& index,
    std::string_view query,
    size_t maxResults = 8,
    bool resolveIcons = true);

// Scans the filesystem under `roots` up to `maxDepth` and `maxEntries`,
// skipping noisy cache/VCS/build directories.
std::vector<IndexedFile> indexDirectoryRoots(
    const std::vector<std::string>& roots,
    const std::string& homeDir,
    int maxDepth = 6,
    size_t maxEntries = 50000);

class SearchEngine
{
public:
    explicit SearchEngine(cutefish::base::EventLoop& loop, std::vector<std::string> customRoots = {});
    ~SearchEngine();

    SearchEngine(const SearchEngine&) = delete;
    SearchEngine& operator=(const SearchEngine&) = delete;

    // Triggers a background file index refresh if not already indexing
    // and either never indexed or stale.
    void refreshFileIndexIfNeeded(bool force = false);
    bool isIndexingFiles() const { return m_indexing; }
    size_t indexedFileCount() const { return m_fileIndex.size(); }

    SearchResults search(std::string_view query, size_t maxApps = 6, size_t maxFiles = 8) const;

    static bool launchApp(const cutefish::base::DesktopEntry& entry,
                          const std::string& activationToken = {});
    static void openFile(const std::string& path,
                         const std::string& activationToken = {},
                         std::function<void(bool)> done = {});

    cutefish::base::Signal<> indexUpdated;

private:
    cutefish::base::EventLoop& m_loop;
    cutefish::base::ApplicationRegistry& m_registry;
    std::vector<std::string> m_customRoots;
    cutefish::base::Subscription m_registryChanged;
    cutefish::base::Job m_indexJob;
    std::vector<IndexedFile> m_fileIndex;
    std::chrono::steady_clock::time_point m_lastIndexedAt{};
    bool m_indexing = false;
};

} // namespace spotlight
