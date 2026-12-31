#ifndef _INCLUDE_CLEANER_REGEX_FILTER_H_
#define _INCLUDE_CLEANER_REGEX_FILTER_H_

// Deliberately free of any Source SDK / SourceMod includes: RE2 and the SDK
// headers define conflicting macros, so everything RE2-related lives in
// regex_filter.cpp and is only reachable through this tiny interface.

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace cleaner
{

struct LoadReport
{
	bool opened = false;                 // config file could be opened
	size_t loaded = 0;                   // patterns now active
	size_t failed = 0;                   // lines that did not compile
	size_t duplicates = 0;               // identical patterns skipped
	std::vector<std::string> messages;   // human readable warnings / errors
};

class RegexFilter
{
public:
	RegexFilter();
	~RegexFilter();

	RegexFilter(const RegexFilter &) = delete;
	RegexFilter &operator=(const RegexFilter &) = delete;

	// Parses `path` and, if the file could be opened, atomically replaces the
	// active pattern set. If it can't be opened the previous set is kept.
	// Thread-safe with respect to Matches().
	LoadReport Load(const char *path);

	// True if `msg` fully matches any active pattern (RE2::FullMatch with
	// dot_nl, i.e. '.' also matches the trailing '\n' of console lines).
	bool Matches(const char *msg) const;

	// Drops all patterns.
	void Clear();

	size_t Count() const;

	// One entry per active pattern, in file order.
	struct RuleInfo
	{
		std::string pattern;
		unsigned int line;
		unsigned int hits;
	};
	std::vector<RuleInfo> Snapshot() const;

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};

} // namespace cleaner

#endif // _INCLUDE_CLEANER_REGEX_FILTER_H_
