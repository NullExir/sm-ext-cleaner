#include "extension.h"
#include "sigs.h"
#include "regex_filter.h"

#include <cstdarg>
#include <cstdio>

using namespace std;

#define TIER0_NAME  SOURCE_BIN_PREFIX "tier0" SOURCE_BIN_SUFFIX SOURCE_BIN_EXT

Cleaner g_Cleaner;
SMEXT_LINK(&g_Cleaner);

CDetour *g_pDetour = 0;

// Regex patterns from configs/cleaner.cfg. A console line is dropped when it
// FULLY matches one of them (RE2::FullMatch, '.' also matches '\n'), so write
// patterns like ".*some text.*".
static cleaner::RegexFilter g_Filter;

// Set while the extension prints its own output (config reload, "sm cleaner
// list", ...) so a bad/greedy pattern can never swallow our own diagnostics.
static thread_local bool g_bBypass = false;

struct BypassScope
{
	bool prev;
	BypassScope() : prev(g_bBypass) { g_bBypass = true; }
	~BypassScope() { g_bBypass = prev; }
};

static void Say(const char *fmt, ...)
{
	char buffer[1024];

	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buffer, sizeof(buffer), fmt, ap);
	va_end(ap);

	BypassScope bypass;
	rootconsole->ConsolePrint("%s", buffer);
}

#if defined(SIG_LINUX) || defined(SIG_WINDOWS)
DETOUR_DECL_MEMBER4(Detour_LogDirect, LoggingResponse_t, LoggingChannelID_t, channelID, LoggingSeverity_t, severity, Color, color, const tchar *, pMessage)
{
	if (!g_bBypass && g_Filter.Matches(pMessage))
		return LR_CONTINUE;

	return DETOUR_MEMBER_CALL(Detour_LogDirect)(channelID, severity, color, pMessage);
}
#else
DETOUR_DECL_STATIC2(Detour_DefSpew, SpewRetval_t, SpewType_t, channel, char *, text)
{
	if (!g_bBypass && g_Filter.Matches(text))
		return SPEW_CONTINUE;

	return DETOUR_STATIC_CALL(Detour_DefSpew)(channel, text);
}
#endif

// (Re)reads configs/cleaner.cfg. On failure to open the file the previously
// loaded patterns stay active.
static bool LoadConfig()
{
	char szPath[256];
	g_pSM->BuildPath(Path_SM, szPath, sizeof(szPath), "configs/cleaner.cfg");

	const cleaner::LoadReport report = g_Filter.Load(szPath);

	for (const auto &msg : report.messages)
		Say("[CLEANER] %s", msg.c_str());

	if (!report.opened)
		return false;

	Say("[CLEANER] %u pattern(s) active from cleaner.cfg (%u invalid, %u duplicate)",
		(unsigned)report.loaded, (unsigned)report.failed, (unsigned)report.duplicates);

	return true;
}

class CleanerRootCommand : public IRootConsoleCommand
{
public:
	void OnRootConsoleCommand(const char *cmdname, const ICommandArgs *args) override
	{
		const char *sub = args->ArgC() > 2 ? args->Arg(2) : "";

		if (strcmp(sub, "reload") == 0)
		{
			LoadConfig();
			return;
		}

		if (strcmp(sub, "list") == 0)
		{
			const auto rules = g_Filter.Snapshot();
			Say("[CLEANER] %u active pattern(s):", (unsigned)rules.size());
			for (const auto &rule : rules)
			{
				Say("  L%-4u hits=%-8u %.200s%s", rule.line, rule.hits, rule.pattern.c_str(),
					rule.pattern.size() > 200 ? "..." : "");
			}
			return;
		}

		Say("[CLEANER] Console Cleaner commands:");
		rootconsole->DrawGenericOption("reload", "Reload configs/cleaner.cfg");
		rootconsole->DrawGenericOption("list", "List active patterns with hit counts");
	}
};

static CleanerRootCommand g_RootCommand;
static bool g_bRootCommandAdded = false;

bool Cleaner::SDK_OnLoad(char *error, size_t maxlength, bool late)
{
	CDetourManager::Init(g_pSM->GetScriptingEngine(), 0);

	Say("[CLEANER] Reading patterns to clean from 'cleaner.cfg'");
	if (!LoadConfig())
		Say("[CLEANER] No patterns loaded; the extension stays idle until the file exists and 'sm cleaner reload' is run");

	// init our detours
#if defined(SIG_LINUX) || defined(SIG_WINDOWS)
#ifdef PLATFORM_WINDOWS
	HMODULE tier0 = GetModuleHandle(TIER0_NAME);
	void * fn = memutils->FindPattern(tier0, SIG_WINDOWS, SIG_WIN_SIZE);
#elif defined PLATFORM_LINUX
	void * tier0 = dlopen(TIER0_NAME, RTLD_NOW);
	void * fn = memutils->ResolveSymbol(tier0, SIG_LINUX);
	dlclose(tier0);
#else
	#error "Unsupported OS"
#endif

	if (!fn)
	{
		Say("[CLEANER] Failed to find signature. Please contact the author.");
		return false;
	}

#if defined SIG_LINUX_OFFSET
#ifdef PLATFORM_LINUX
	fn = (void *)((intptr_t)fn + SIG_LINUX_OFFSET);
#endif
#endif

	g_pDetour = DETOUR_CREATE_MEMBER(Detour_LogDirect, fn);
#else
	g_pDetour = DETOUR_CREATE_STATIC(Detour_DefSpew, (gpointer)GetSpewOutputFunc());
#endif

	if (g_pDetour == NULL)
	{
		Say("[CLEANER] Failed to initialize the detours. Please contact the author.");
		return false;
	}

	g_pDetour->EnableDetour();

	g_bRootCommandAdded = rootconsole->AddRootConsoleCommand3("cleaner", "Console Cleaner commands", &g_RootCommand);

	return true;
}

void Cleaner::SDK_OnUnload()
{
	if (g_bRootCommandAdded)
	{
		rootconsole->RemoveRootConsoleCommand("cleaner", &g_RootCommand);
		g_bRootCommandAdded = false;
	}

	if(g_pDetour)
	{
		g_pDetour->Destroy();
		g_pDetour = NULL;
	}

	g_Filter.Clear();
}
