#include "regex_filter.h"

// The extension is built with -DPOSIX (Source SDK convention), which clashes
// with the RE2::Options::POSIX enumerator. Nothing in this file needs it.
#ifdef POSIX
#undef POSIX
#endif

#include <re2/re2.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <unordered_set>
#include <utility>

namespace cleaner
{

namespace
{

struct Rule
{
	std::unique_ptr<re2::RE2> re;
	std::string pattern;
	unsigned int line = 0;
	mutable std::atomic<unsigned int> hits{0};
};

using RuleList = std::vector<std::unique_ptr<Rule>>;

std::string Preview(const std::string &s)
{
	return s.size() <= 80 ? s : s.substr(0, 77) + "...";
}

} // namespace

struct RegexFilter::Impl
{
	mutable std::shared_mutex mutex;
	std::shared_ptr<const RuleList> rules = std::make_shared<const RuleList>();
	// Lets Matches() skip locking entirely when there is nothing to match.
	std::atomic<size_t> count{0};
};

RegexFilter::RegexFilter() : m_impl(new Impl) {}
RegexFilter::~RegexFilter() = default;

LoadReport RegexFilter::Load(const char *path)
{
	LoadReport report;

	std::ifstream in(path, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		report.messages.push_back(std::string("Could not open '") + path + "'; keeping previous patterns");
		return report;
	}
	report.opened = true;

	auto fresh = std::make_shared<RuleList>();
	std::unordered_set<std::string> seen;

	std::string line;
	unsigned int lineNo = 0;
	while (std::getline(in, line))
	{
		++lineNo;

		// UTF-8 BOM (Windows editors) would otherwise glue itself to the first pattern.
		if (lineNo == 1 && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
			static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF)
		{
			line.erase(0, 3);
		}

		// Drop CR/LF and other control characters (keep TAB: it is legal in a pattern).
		// Bytes >= 0x80 are kept so UTF-8 patterns work; RE2 rejects invalid UTF-8 itself.
		line.erase(std::remove_if(line.begin(), line.end(), [](char c) {
			unsigned char u = static_cast<unsigned char>(c);
			return (u < 32 && u != '\t') || u == 127;
		}), line.end());

		if (line.empty())
			continue;
		if (line.size() >= 2 && line[0] == '/' && line[1] == '/')
			continue;

		if (!seen.insert(line).second)
		{
			++report.duplicates;
			continue;
		}

		re2::RE2::Options options;
		options.set_dot_nl(true);        // '.' matches '\n' (console lines end in one)
		options.set_log_errors(false);   // we report errors ourselves
		options.set_never_capture(true); // no capture groups needed -> faster

		auto rule = std::make_unique<Rule>();
		rule->re = std::make_unique<re2::RE2>(line, options);
		if (!rule->re->ok())
		{
			++report.failed;
			report.messages.push_back("L" + std::to_string(lineNo) + ": invalid regex '" + Preview(line) + "': " + rule->re->error());
			continue;
		}

		// A pattern that swallows everything would silence the whole console,
		// including SourceMod errors. Allow it, but make it loud.
		if (re2::RE2::FullMatch(re2::StringPiece(""), *rule->re) && re2::RE2::FullMatch(re2::StringPiece("x\n"), *rule->re))
			report.messages.push_back("L" + std::to_string(lineNo) + ": WARNING pattern '" + Preview(line) + "' matches (nearly) everything and will hide the whole console");

		rule->pattern = line;
		rule->line = lineNo;
		fresh->push_back(std::move(rule));
	}

	report.loaded = fresh->size();

	std::shared_ptr<const RuleList> next = std::move(fresh);
	std::shared_ptr<const RuleList> old;
	{
		std::unique_lock<std::shared_mutex> lock(m_impl->mutex);
		old = std::move(m_impl->rules);
		m_impl->rules = std::move(next);
		m_impl->count.store(m_impl->rules->size(), std::memory_order_release);
	}
	// `old` (and its compiled regexes) is destroyed here, outside the lock.
	return report;
}

bool RegexFilter::Matches(const char *msg) const
{
	if (!msg || m_impl->count.load(std::memory_order_acquire) == 0)
		return false;

	const re2::StringPiece text(msg, std::strlen(msg));

	std::shared_lock<std::shared_mutex> lock(m_impl->mutex);
	for (const auto &rule : *m_impl->rules)
	{
		if (re2::RE2::FullMatch(text, *rule->re))
		{
			rule->hits.fetch_add(1, std::memory_order_relaxed);
			return true;
		}
	}
	return false;
}

void RegexFilter::Clear()
{
	std::shared_ptr<const RuleList> old;
	{
		std::unique_lock<std::shared_mutex> lock(m_impl->mutex);
		old = std::move(m_impl->rules);
		m_impl->rules = std::make_shared<const RuleList>();
		m_impl->count.store(0, std::memory_order_release);
	}
}

size_t RegexFilter::Count() const
{
	return m_impl->count.load(std::memory_order_acquire);
}

std::vector<RegexFilter::RuleInfo> RegexFilter::Snapshot() const
{
	std::vector<RuleInfo> out;
	std::shared_lock<std::shared_mutex> lock(m_impl->mutex);
	out.reserve(m_impl->rules->size());
	for (const auto &rule : *m_impl->rules)
		out.push_back({rule->pattern, rule->line, rule->hits.load(std::memory_order_relaxed)});
	return out;
}

} // namespace cleaner
