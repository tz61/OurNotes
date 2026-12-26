#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/util.h"

namespace on::pdf {

// The files with one of `endings` (".tex", in lower case) in an archive as arXiv gives a paper's source:
// a gzipped tar file, a tar file, or one gzipped file, then named "main.tex". By their names in it.
// The others are passed over as it is read: it is not held in memory, nor written anywhere. No more
// than `most` bytes of them together. Throws on::Error when it is none of these (as a PDF).
std::map<std::string, std::string> packedTexts(const fs::path& archive, const std::vector<std::string>& endings, size_t most);

} // namespace on::pdf
