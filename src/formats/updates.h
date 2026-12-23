#pragma once

#include <string>

namespace on::formats {

// A release of OurNotes on GitHub.
struct Release {
    std::string version;  // "0.3.0"
    std::string page;     // where it is downloaded
};

// GitHub's answer about the latest release (JSON). Throws MetadataError if it names none
// that can be downloaded (one still being put together has no files).
Release parseLatestRelease(const std::string& body);

// The latest release on GitHub. Nothing is sent but the program's name and version.
// Throws MetadataError (no network, GitHub refusing).
Release latestRelease();

// Whether version `a` is after `b`: numbers with dots, a "v" in front allowed ("0.10.0"
// is after "0.9.1"). What is no version is after none.
bool isNewerVersion(const std::string& a, const std::string& b);

} // namespace on::formats
