#pragma once
// Writing the answers. Requests are plain text, so nothing here reads JSON.
#include <string>
#include <vector>

#include "Assets.h"
#include "bb/Protocol.h"
#include "bb/Status.h"

namespace bb {
	// A text in quotes. Bytes that are not UTF-8, which programs may print, become U+FFFD.
	std::string JsonText(const std::string &text);
	std::string JsonList(const std::vector<std::string> &texts);

	// {"ok":..., "message":..., "output":[...]}
	std::string JsonResult(const Result &result, const std::vector<std::string> &output = {});
	// {"path":..., "size":..., "sha256":...}
	std::string JsonAsset(const Asset &asset);
	std::string JsonStatus(const Status &status);
} // namespace bb
