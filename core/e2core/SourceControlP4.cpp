//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Perforce source control provider (p4 command line client)
//////////////////////////////////////////////////////////////////////////////////

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#endif

#include <stdlib.h>

#include "core/core_common.h"
#include "SourceControlP4.h"

#ifdef ENABLE_SOURCE_CONTROL

using namespace Threading;

// global options of every p4 call: script output, tagged fields; RunCommand adds the network wait limit
static constexpr const char* P4_GLOBAL_OPTIONS = "-s -ztag -zprog=e2core";

// 'add', 'edit' or 'reopen' with the file type option, SC_FILETYPE_AUTO leaves the type to the server
static EqString p4TypedCommand(const char* command, ESourceControlFileType fileType)
{
	if (fileType == SC_FILETYPE_BINARY)
		return EqString::Format("%s -t binary", command);
	return command;
}

//-------------------------------------------------------------------------------------------------
// Process runner
//-------------------------------------------------------------------------------------------------

#ifdef _WIN32
using P4Pipe = HANDLE;

static void p4WriteAndClosePipe(P4Pipe pipe, EqStringRef data)
{
	DWORD bytesWritten = 0;
	if (data.Length())
		WriteFile(pipe, data.ToCString(), static_cast<DWORD>(data.Length()), &bytesWritten, nullptr);
	CloseHandle(pipe);
}
#else
using P4Pipe = int;

static void p4WriteAndClosePipe(P4Pipe pipe, EqStringRef data)
{
	int position = 0;
	while (position < data.Length())
	{
		const ssize_t written = write(pipe, data.ToCString() + position, data.Length() - position);
		if (written <= 0)
			break;
		position += static_cast<int>(written);
	}
	close(pipe);
}
#endif // _WIN32

// Writes the input of the process while its output is read: p4 prints results before it has read
// a long file list, both sides would wait for a full pipe.
class P4InputWriter : public CEqThread
{
public:
	P4InputWriter(P4Pipe pipe, EqStringRef input)
		: m_pipe(pipe), m_input(input)
	{
	}

protected:
	int Run() override
	{
		p4WriteAndClosePipe(m_pipe, m_input);
		return 0;
	}

	P4Pipe		m_pipe;
	EqStringRef	m_input;
};

#ifdef _WIN32

// runs a command line, writes 'input' to its stdin and collects stdout and stderr
static bool p4RunProcess(const char* cmdLine, const char* workDir, EqStringRef input, EqString& output, int& exitCode)
{
	SECURITY_ATTRIBUTES secAttrs{};
	secAttrs.nLength = sizeof(secAttrs);
	secAttrs.bInheritHandle = TRUE;

	HANDLE outRead = nullptr;
	HANDLE outWrite = nullptr;
	if (!CreatePipe(&outRead, &outWrite, &secAttrs, 0))
		return false;

	HANDLE inRead = nullptr;
	HANDLE inWrite = nullptr;
	if (!CreatePipe(&inRead, &inWrite, &secAttrs, 0))
	{
		CloseHandle(outRead);
		CloseHandle(outWrite);
		return false;
	}

	// only the child ends are inherited
	SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW startInfo{};
	startInfo.cb = sizeof(startInfo);
	startInfo.dwFlags = STARTF_USESTDHANDLES;
	startInfo.hStdInput = inRead;
	startInfo.hStdOutput = outWrite;
	startInfo.hStdError = outWrite;

	EqWString cmdLineW;
	AnsiUnicodeConverter(cmdLineW, cmdLine);

	EqWString workDirW;
	if (workDir && *workDir)
		AnsiUnicodeConverter(workDirW, workDir);

	// CreateProcess may modify the command line buffer
	PROCESS_INFORMATION procInfo{};
	const BOOL started = CreateProcessW(nullptr, cmdLineW.GetData(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
		workDirW.Length() ? workDirW.ToCString() : nullptr, &startInfo, &procInfo);
	const DWORD startError = started ? 0 : GetLastError();

	// read returns when all write ends are closed, so close ours
	CloseHandle(outWrite);
	CloseHandle(inRead);

	if (!started)
	{
		MsgWarning("p4: can not run '%s' (error %u)\n", cmdLine, startError);
		CloseHandle(outRead);
		CloseHandle(inWrite);
		return false;
	}

	// closed stdin also makes password prompts fail instead of waiting
	P4InputWriter inputWriter(inWrite, input);
	if (input.Length())
		inputWriter.StartThread("p4Input");
	else
		p4WriteAndClosePipe(inWrite, input);

	char readBuffer[1024];
	DWORD bytesRead = 0;
	while (ReadFile(outRead, readBuffer, sizeof(readBuffer), &bytesRead, nullptr) && bytesRead > 0)
		output.Append(readBuffer, static_cast<int>(bytesRead));

	inputWriter.WaitForThread();
	WaitForSingleObject(procInfo.hProcess, INFINITE);

	DWORD processExitCode = 0;
	GetExitCodeProcess(procInfo.hProcess, &processExitCode);
	exitCode = static_cast<int>(processExitCode);

	CloseHandle(procInfo.hProcess);
	CloseHandle(procInfo.hThread);
	CloseHandle(outRead);

	return true;
}

static EqString p4QuoteArg(EqStringRef arg)
{
	// file paths can not contain quotes on Windows
	return EqString::Format("\"%s\"", arg.ToCString());
}

static int p4GetFileAccess(EqStringRef fullPath)
{
	EqWString pathW;
	AnsiUnicodeConverter(pathW, fullPath);

	const DWORD attributes = GetFileAttributesW(pathW.ToCString());
	if (attributes == INVALID_FILE_ATTRIBUTES)
		return -1;

	return (attributes & FILE_ATTRIBUTE_READONLY) ? 0 : 1;
}

// clears the read-only attribute p4 sets on files that are not opened
static bool p4MakeWritable(EqStringRef fullPath)
{
	EqWString pathW;
	AnsiUnicodeConverter(pathW, fullPath);

	const DWORD attributes = GetFileAttributesW(pathW.ToCString());
	if (attributes == INVALID_FILE_ATTRIBUTES)
		return false;

	return SetFileAttributesW(pathW.ToCString(), attributes & ~FILE_ATTRIBUTE_READONLY) != FALSE;
}

// p4.exe from PATH, otherwise from the Perforce installation directory (P4INSTROOT is set by the
// installer). Debugging from Visual Studio replaces PATH with the binaries directory.
static EqString p4FindExecutable()
{
	wchar_t pathW[MAX_PATH]{ 0 };
	if (SearchPathW(nullptr, L"p4.exe", nullptr, MAX_PATH, pathW, nullptr))
	{
		EqString path;
		AnsiUnicodeConverter(path, pathW);
		return path;
	}

	static const HKEY s_rootKeys[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
	for (HKEY rootKey : s_rootKeys)
	{
		DWORD size = sizeof(pathW);
		if (RegGetValueW(rootKey, L"SOFTWARE\\Perforce\\Environment", L"P4INSTROOT", RRF_RT_REG_SZ, nullptr, pathW, &size) != ERROR_SUCCESS)
			continue;

		EqString installDir;
		AnsiUnicodeConverter(installDir, pathW);

		const EqString path = fnmPathCombine(installDir, "p4.exe");
		if (p4GetFileAccess(path) != -1)
			return path;
	}

	return "p4";
}

#else

static bool p4RunProcess(const char* cmdLine, const char* workDir, EqStringRef input, EqString& output, int& exitCode)
{
	int outPipe[2];
	if (pipe(outPipe) != 0)
		return false;

	int inPipe[2];
	if (pipe(inPipe) != 0)
	{
		close(outPipe[0]);
		close(outPipe[1]);
		return false;
	}

	const pid_t pid = fork();
	if (pid == 0)
	{
		dup2(inPipe[0], STDIN_FILENO);
		dup2(outPipe[1], STDOUT_FILENO);
		dup2(outPipe[1], STDERR_FILENO);
		close(inPipe[0]);
		close(inPipe[1]);
		close(outPipe[0]);
		close(outPipe[1]);

		if (workDir && *workDir && chdir(workDir) != 0)
			_exit(127);

		execl("/bin/sh", "sh", "-c", cmdLine, static_cast<char*>(nullptr));
		_exit(127);
	}

	close(inPipe[0]);
	close(outPipe[1]);

	if (pid < 0)
	{
		close(inPipe[1]);
		close(outPipe[0]);
		return false;
	}

	P4InputWriter inputWriter(inPipe[1], input);
	if (input.Length())
		inputWriter.StartThread("p4Input");
	else
		p4WriteAndClosePipe(inPipe[1], input);

	char readBuffer[1024];
	ssize_t bytesRead = 0;
	while ((bytesRead = read(outPipe[0], readBuffer, sizeof(readBuffer))) > 0)
		output.Append(readBuffer, static_cast<int>(bytesRead));
	close(outPipe[0]);
	inputWriter.WaitForThread();

	int status = 0;
	waitpid(pid, &status, 0);
	exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;

	// 127 is the shell's 'command not found' (or a failed chdir), the same as CreateProcess failing
	return exitCode != 127;
}

static EqString p4QuoteArg(EqStringRef arg)
{
	EqString quoted("'");
	for (int i = 0; i < arg.Length(); ++i)
	{
		if (arg[i] == '\'')
			quoted.Append("'\\''");
		else
			quoted.Append(arg[i]);
	}
	quoted.Append('\'');
	return quoted;
}

static int p4GetFileAccess(EqStringRef fullPath)
{
	if (access(fullPath, F_OK) != 0)
		return -1;

	return access(fullPath, W_OK) == 0 ? 1 : 0;
}

static bool p4MakeWritable(EqStringRef fullPath)
{
	struct stat fileStat;
	if (stat(fullPath, &fileStat) != 0)
		return false;

	return chmod(fullPath, fileStat.st_mode | S_IWUSR) == 0;
}

// the shell finds p4 in PATH
static EqString p4FindExecutable()
{
	return "p4";
}

#endif // _WIN32

//-------------------------------------------------------------------------------------------------
// Output parsing
//-------------------------------------------------------------------------------------------------

static int p4PathHash(EqStringRef path)
{
	constexpr int MULTIPLIER = 37;

	int hash = 0;
	for (int i = 0; i < path.Length(); ++i)
	{
		char chr = path[i];
		if (chr == '/' || chr == '\\')
			chr = CORRECT_PATH_SEPARATOR;
		hash = MULTIPLIER * hash + static_cast<int>(CType::LowerChar(chr));
	}

	return hash;
}

static void p4ParseOutput(EqStringRef output, P4Result& result)
{
	int lineStart = 0;
	while (lineStart < output.Length())
	{
		int lineEnd = output.Find('\n', true, lineStart);
		if (lineEnd == -1)
			lineEnd = output.Length();

		const EqStringRef line = output.Mid(lineStart, lineEnd - lineStart).TrimChar('\r', false, true);
		lineStart = lineEnd + 1;

		const int prefixEnd = line.Find(':', true);
		if (prefixEnd == -1)
		{
			if (line.Length())
				result.messages.append(line);
			continue;
		}

		const EqStringRef prefix = line.Left(prefixEnd);
		const EqStringRef text = line.Mid(prefixEnd + 1, line.Length() - prefixEnd - 1).TrimSpaces(true, false);

		// tagged fields are 'info1: key value', nested levels are 'info2:'...
		if (prefix.Length() > 4 && !prefix.Left(4).Compare("info") && CType::IsDigit(prefix[4]))
		{
			const int keyEnd = text.Find(' ', true);

			P4Field& field = result.fields.append();
			if (keyEnd == -1)
			{
				field.key = text;
			}
			else
			{
				field.key = text.Left(keyEnd);
				field.value = text.Mid(keyEnd + 1, text.Length() - keyEnd - 1);
			}
			continue;
		}

		if (!prefix.Compare("exit"))
		{
			result.exitCode = atoi(text);
			continue;
		}

		result.messages.append(line);
	}
}

const P4Field* P4Result::FindField(EqStringRef key) const
{
	for (const P4Field& field : fields)
	{
		if (!field.key.Compare(key))
			return &field;
	}
	return nullptr;
}

bool P4Result::HasMessage(EqStringRef text) const
{
	for (const EqString& message : messages)
	{
		if (message.Find(text, false) != -1)
			return true;
	}
	return false;
}

bool P4Result::HasError() const
{
	for (const EqString& message : messages)
	{
		if (!message.Left(6).Compare("error:"))
			return true;
	}
	return false;
}

static EP4FileState p4StateFromOpenAction(EqStringRef action)
{
	if (!action.Compare("add") || !action.Compare("move/add") || !action.Compare("branch"))
		return P4_FILE_OPENED_ADD;

	if (!action.Compare("delete") || !action.Compare("move/delete"))
		return P4_FILE_OPENED_DELETE;

	return P4_FILE_OPENED_EDIT;
}

static int p4ChangeFromField(const P4Field* field)
{
	if (!field)
		return -1;
	if (!field->value.Compare("default"))
		return 0;
	return atoi(field->value);
}

// state of an fstat record
static P4FileInfo p4FileInfoFromRecord(const P4Field* action, const P4Field* change, const P4Field* headAction)
{
	P4FileInfo info;
	if (action)
	{
		info.state = p4StateFromOpenAction(action->value);
		info.change = p4ChangeFromField(change);
	}
	else if (headAction && (!headAction->value.Compare("delete") || !headAction->value.Compare("move/delete")))
	{
		// deleted at head revision, can be added again
		info.state = P4_FILE_NOT_IN_DEPOT;
	}
	else
	{
		info.state = P4_FILE_SYNCED;
	}
	return info;
}

static void p4PrintMessages(const P4Result& result)
{
	for (const EqString& message : result.messages)
		MsgWarning("p4: %s\n", message.ToCString());
}

//-------------------------------------------------------------------------------------------------
// Provider
//-------------------------------------------------------------------------------------------------

CSourceControlP4::CSourceControlP4(EqStringRef workDir, EqStringRef executable, EqStringRef defaultChangelistDesc, bool addNewFiles, int connectTimeout, int commandTimeout)
	: m_workDir(workDir)
	, m_executable(executable)
	, m_defaultChangelistDesc(defaultChangelistDesc)
	, m_connectTimeout(connectTimeout)
	, m_commandTimeout(commandTimeout)
	, m_addNewFiles(addNewFiles)
{
}

CSourceControlP4::~CSourceControlP4()
{
	if (m_offlineFiles.size())
		MsgWarning("Source control (p4): %d files were written offline, run 'p4 reconcile' for them\n", m_offlineFiles.size());
}

// maxWait is the network wait limit in seconds, 0 for the command timeout
bool CSourceControlP4::RunCommand(EqStringRef args, P4Result& result, EqStringRef input, int maxWait)
{
	if (!m_executable.Length())
		m_executable = p4FindExecutable();

	EqString cmdLine(p4QuoteArg(m_executable));
	cmdLine.AppendFmt(" %s -v net.maxwait=%d ", P4_GLOBAL_OPTIONS, maxWait > 0 ? maxWait : m_commandTimeout);
	cmdLine.Append(args);

	DevMsg(DEVMSG_FS, "%s\n", cmdLine.ToCString());

	EqString output;
	result.started = p4RunProcess(cmdLine, m_workDir, input, output, result.exitCode);
	if (!result.started)
		return false;

	p4ParseOutput(output, result);
	return result.Succeeded();
}

// returns true and sets the provider offline when the server can not be used at all
bool CSourceControlP4::CheckConnectionError(const P4Result& result)
{
	if (!result.started)
	{
		GoOffline(EqString::Format("can not run '%s', set 'Executable' in the 'SourceControl p4' section of E2.CONFIG", m_executable.ToCString()));
		return true;
	}

	static constexpr const char* s_connectionErrors[] = {
		"Connect to server failed",
		"P4PASSWD",
		"session has expired",
		"please login",
		"Perforce password",
	};

	for (const char* errorText : s_connectionErrors)
	{
		if (!result.HasMessage(errorText))
			continue;

		p4PrintMessages(result);
		GoOffline("can not connect to the server, check P4PORT or run 'p4 login'");
		return true;
	}

	return false;
}

void CSourceControlP4::GoOffline(EqStringRef reason)
{
	if (m_offline)
		return;

	m_offline = true;
	m_connected = false;
	MsgWarning("Source control (p4) is offline: %s\n", reason.ToCString());
	SetStatus(SC_STATUS_OFFLINE, reason);
}

// remembers a file written, removed or renamed while offline for ReconcileOfflineFiles
void CSourceControlP4::TrackOfflineFile(EqStringRef fullPath)
{
	if (!IsUnderClientRoot(fullPath))
		return;

	P4OfflineFile& file = m_offlineFiles[p4PathHash(fullPath)];
	file.path = fullPath;
	file.changelistDesc = GetCurrentChangelistDesc();
}

// a file written while offline: p4 sets read-only files that are not opened, the write would fail
void CSourceControlP4::PrepareOfflineFileWrite(EqStringRef fullPath)
{
	if (!IsUnderClientRoot(fullPath))
		return;

	if (p4GetFileAccess(fullPath) == 0)
		p4MakeWritable(fullPath);

	TrackOfflineFile(fullPath);
}

// opens the files written while offline in the changelists they were written for
void CSourceControlP4::ReconcileOfflineFiles()
{
	if (!m_offlineFiles.size())
		return;

	Array<EqString> changelistDescs{ PP_SL };
	for (auto it = m_offlineFiles.begin(); !it.atEnd(); ++it)
	{
		bool found = false;
		for (const EqString& desc : changelistDescs)
		{
			if (!desc.CompareCaseIns(it->changelistDesc))
			{
				found = true;
				break;
			}
		}

		if (!found)
			changelistDescs.append(it->changelistDesc);
	}

	// edited, new and removed files, file names are read from stdin
	const char* command = m_addNewFiles ? "-x - reconcile" : "-x - reconcile -e -d";

	int numOpened = 0;
	for (const EqString& desc : changelistDescs)
	{
		EqString fileList;
		for (auto it = m_offlineFiles.begin(); !it.atEnd(); ++it)
		{
			if (it->changelistDesc.CompareCaseIns(desc))
				continue;

			fileList.Append(it->path);
			fileList.Append('\n');
		}

		P4Result result;
		RunChangelistCommand(desc, command, "", result, fileList);

		// offline again, the files are reconciled by the next attempt
		if (m_offline)
			return;

		for (const P4Field& field : result.fields)
		{
			if (!field.key.Compare("clientFile"))
				++numOpened;
		}

		// warnings are unchanged files
		for (const EqString& message : result.messages)
		{
			if (!message.Left(6).Compare("error:"))
				MsgWarning("p4: %s\n", message.ToCString());
		}
	}

	MsgInfo("* Source control: reconciled %d files written offline, %d opened\n", m_offlineFiles.size(), numOpened);
	m_offlineFiles.clear();
}

bool CSourceControlP4::EnsureConnected()
{
	if (m_offline)
		return false;

	if (m_connected)
		return true;

	SetStatus(SC_STATUS_CONNECTING, nullptr);

	// a server that can not be reached fails by the short connection timeout
	P4Result infoResult;
	RunCommand("info", infoResult, nullptr, m_connectTimeout);
	if (CheckConnectionError(infoResult))
		return false;

	const P4Field* clientName = infoResult.FindField("clientName");
	const P4Field* clientRoot = infoResult.FindField("clientRoot");
	const P4Field* userName = infoResult.FindField("userName");
	if (!clientName || !userName || !clientName->value.Compare("*unknown*"))
	{
		p4PrintMessages(infoResult);
		GoOffline("no p4 client workspace for the working directory");
		return false;
	}

	// 'p4 info' does not require a login, check the ticket explicitly
	P4Result loginResult;
	RunCommand("login -s", loginResult, nullptr, m_connectTimeout);
	if (CheckConnectionError(loginResult))
		return false;

	if (!loginResult.Succeeded())
	{
		p4PrintMessages(loginResult);
		GoOffline("not logged in, run 'p4 login'");
		return false;
	}

	m_clientName = clientName->value;
	m_userName = userName->value;

	// 'null' root is used by clients with alternate roots only
	if (clientRoot && clientRoot->value.CompareCaseIns("null"))
	{
		EqString clientRootPath(clientRoot->value);
		fnmPathFixSeparators(clientRootPath);
		m_clientRoot = clientRootPath.TrimChar(CORRECT_PATH_SEPARATOR, false, true);
	}

	m_connected = true;
	MsgInfo("* Source control: p4 client '%s', user '%s'\n", m_clientName.ToCString(), m_userName.ToCString());
	SetStatus(SC_STATUS_ONLINE, nullptr);

	return true;
}

EqStringRef CSourceControlP4::GetCurrentChangelistDesc() const
{
	const EqStringRef scopeDesc = GetScopeChangelistDesc();
	if (scopeDesc.Length())
		return scopeDesc;
	return m_defaultChangelistDesc;
}

// finds a pending changelist with the description or creates a new one
int CSourceControlP4::EnsureChangelist(EqStringRef desc)
{
	const int descHash = p4PathHash(desc);
	auto it = m_changelists.find(descHash);
	if (!it.atEnd())
		return *it;

	// trimmed copy, temp strings are recycled while parsing long outputs
	const EqString wantedDesc(desc.TrimSpaces());

	P4Result changesResult;
	RunCommand(EqString::Format("changes -s pending -l -c %s -u %s", p4QuoteArg(m_clientName).ToCString(), p4QuoteArg(m_userName).ToCString()), changesResult);
	if (CheckConnectionError(changesResult))
		return -1;

	// records start with 'change', the first description line comes as 'desc'
	int change = -1;
	int foundChange = -1;
	for (const P4Field& field : changesResult.fields)
	{
		if (!field.key.Compare("change"))
		{
			change = atoi(field.value);
			continue;
		}

		if (field.key.Compare("desc") || change <= 0)
			continue;

		if (!field.value.TrimSpaces().CompareCaseIns(wantedDesc))
		{
			foundChange = change;
			break;
		}
	}

	if (foundChange <= 0)
	{
		EqString spec;
		spec.AppendFmt("Change:\tnew\n\nClient:\t%s\n\nUser:\t%s\n\nStatus:\tnew\n\nDescription:\n\t%s\n",
			m_clientName.ToCString(), m_userName.ToCString(), wantedDesc.ToCString());

		P4Result createResult;
		RunCommand("change -i", createResult, spec);
		if (CheckConnectionError(createResult))
			return -1;

		// 'info: Change 1234 created.'
		for (const EqString& message : createResult.messages)
		{
			const int changePos = message.Find("Change ", true);
			if (changePos != -1 && message.Find("created", true) != -1)
			{
				foundChange = atoi(message.ToCString() + changePos + 7);
				break;
			}
		}

		if (foundChange <= 0)
		{
			p4PrintMessages(createResult);
			MsgWarning("p4: can not create changelist '%s'\n", wantedDesc.ToCString());
			return -1;
		}

		MsgInfo("p4: created changelist %d '%s'\n", foundChange, wantedDesc.ToCString());
	}

	m_changelists.insert(descHash, foundChange);
	return foundChange;
}

// runs '<command> -c <changelist> <fileArgs>' for the current changelist
bool CSourceControlP4::RunChangelistCommand(EqStringRef command, EqStringRef fileArgs, P4Result& result, EqStringRef input)
{
	const EqString desc(GetCurrentChangelistDesc());
	return RunChangelistCommand(desc, command, fileArgs, result, input);
}

// runs '<command> -c <changelist> <fileArgs>' for the changelist with the description
bool CSourceControlP4::RunChangelistCommand(EqStringRef desc, EqStringRef command, EqStringRef fileArgs, P4Result& result, EqStringRef input)
{
	// a cached changelist may be submitted or deleted meanwhile, then look it up again once
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		const int change = EnsureChangelist(desc);
		if (change <= 0)
			return false;

		result.fields.clear();
		result.messages.clear();
		result.exitCode = -1;
		result.started = false;

		RunCommand(EqString::Format("%s -c %d %s", command.ToCString(), change, fileArgs.ToCString()), result, input);
		if (CheckConnectionError(result))
			return false;

		const bool staleChange = result.HasMessage(EqString::Format("Change %d", change)) && result.HasError();
		if (!staleChange)
			break;

		auto staleIt = m_changelists.find(p4PathHash(desc));
		if (!staleIt.atEnd())
			m_changelists.remove(staleIt);
	}

	return result.Succeeded();
}

bool CSourceControlP4::IsUnderClientRoot(EqStringRef fullPath) const
{
	if (!m_clientRoot.Length())
		return true;

	if (fullPath.Length() <= m_clientRoot.Length())
		return false;

	if (fullPath[m_clientRoot.Length()] != CORRECT_PATH_SEPARATOR)
		return false;

	return !fullPath.Left(m_clientRoot.Length()).CompareCaseIns(m_clientRoot);
}

const P4KnownDir* CSourceControlP4::FindKnownDir(EqStringRef fullPath) const
{
	for (const P4KnownDir& dir : m_knownDirs)
	{
		if (fullPath.Length() <= dir.path.Length() || fullPath[dir.path.Length()] != CORRECT_PATH_SEPARATOR)
			continue;

		if (!fullPath.Left(dir.path.Length()).CompareCaseIns(dir.path))
			return &dir;
	}
	return nullptr;
}

P4FileInfo CSourceControlP4::GetCachedFileInfo(EqStringRef fullPath) const
{
	auto it = m_fileInfos.find(p4PathHash(fullPath));

	// a checked out directory has all its depot files cached, other files are not in the depot
	const P4KnownDir* knownDir = FindKnownDir(fullPath);
	if (knownDir && (it.atEnd() || it->generation < knownDir->generation))
	{
		P4FileInfo info;
		info.state = P4_FILE_NOT_IN_DEPOT;
		return info;
	}

	if (it.atEnd())
		return P4FileInfo();
	return *it;
}

void CSourceControlP4::SetFileInfo(EqStringRef fullPath, EP4FileState state, int change, bool prepared)
{
	P4FileInfo info;
	info.state = state;
	info.change = change;
	info.generation = m_cacheGeneration;
	info.prepared = prepared;
	m_fileInfos[p4PathHash(fullPath)] = info;
}

// cached state of a file in a checked out directory or of a prepared file, otherwise asks the server
P4FileInfo CSourceControlP4::GetFileInfo(EqStringRef fullPath)
{
	const P4FileInfo cachedInfo = GetCachedFileInfo(fullPath);
	if (cachedInfo.prepared || FindKnownDir(fullPath))
		return cachedInfo;
	return QueryFileInfo(fullPath);
}

P4FileInfo CSourceControlP4::QueryFileInfo(EqStringRef fullPath)
{
	P4FileInfo info;

	P4Result result;
	RunCommand(EqString::Format("fstat %s", p4QuoteArg(fullPath).ToCString()), result);
	if (CheckConnectionError(result))
		return info;

	if (result.FindField("depotFile"))
	{
		info = p4FileInfoFromRecord(result.FindField("action"), result.FindField("change"), result.FindField("headAction"));
	}
	else if (result.HasMessage("no such file"))
	{
		info.state = P4_FILE_NOT_IN_DEPOT;
	}
	else
	{
		// not under the client root or not in the client view
		info.state = P4_FILE_IGNORED;
	}

	SetFileInfo(fullPath, info.state, info.change);
	return info;
}

bool CSourceControlP4::OpenForEdit(EqStringRef fullPath, const P4FileInfo& info, ESourceControlFileType fileType)
{
	if (info.state == P4_FILE_OPENED_DELETE && !RevertKeepFile(fullPath))
		return false;

	P4Result result;
	if (!RunChangelistCommand(p4TypedCommand("edit", fileType), p4QuoteArg(fullPath), result))
	{
		p4PrintMessages(result);
		MsgWarning("p4: can not check out '%s'\n", fullPath.ToCString());
		return false;
	}

	SetFileInfo(fullPath, P4_FILE_OPENED_EDIT, EnsureChangelist(GetCurrentChangelistDesc()));
	DevMsg(DEVMSG_FS, "p4: checked out '%s'\n", fullPath.ToCString());

	return true;
}

// adds the file now, or when the changelist scope of the calling thread is popped
void CSourceControlP4::AddNewFile(EqStringRef fullPath, ESourceControlFileType fileType)
{
	if (!m_addNewFiles)
		return;

	if (DeferScopeAdd(fullPath, fileType))
		return;

	AddFile(fullPath, fileType);
}

bool CSourceControlP4::AddFile(EqStringRef fullPath, ESourceControlFileType fileType)
{
	P4Result result;
	if (!RunChangelistCommand(p4TypedCommand("add", fileType), p4QuoteArg(fullPath), result))
	{
		if (result.HasMessage("ignored file") || result.HasMessage("not in client view"))
		{
			SetFileInfo(fullPath, P4_FILE_IGNORED, -1);
			DevMsg(DEVMSG_FS, "p4: '%s' is ignored\n", fullPath.ToCString());
			return false;
		}

		p4PrintMessages(result);
		MsgWarning("p4: can not add '%s'\n", fullPath.ToCString());
		return false;
	}

	SetFileInfo(fullPath, P4_FILE_OPENED_ADD, EnsureChangelist(GetCurrentChangelistDesc()));
	DevMsg(DEVMSG_FS, "p4: added '%s'\n", fullPath.ToCString());

	return true;
}

// inside a changelist scope moves an opened file into the scope changelist, setting the file type
bool CSourceControlP4::ReopenToCurrentChangelist(EqStringRef fullPath, const P4FileInfo& info, ESourceControlFileType fileType)
{
	if (!GetScopeChangelistDesc().Length())
		return true;

	const int change = EnsureChangelist(GetCurrentChangelistDesc());
	if (change <= 0 || info.change == change)
		return true;

	P4Result result;
	if (!RunChangelistCommand(p4TypedCommand("reopen", fileType), p4QuoteArg(fullPath), result))
	{
		p4PrintMessages(result);
		return false;
	}

	SetFileInfo(fullPath, info.state, change);
	return true;
}

bool CSourceControlP4::RevertKeepFile(EqStringRef fullPath)
{
	P4Result result;
	RunCommand(EqString::Format("revert -k %s", p4QuoteArg(fullPath).ToCString()), result);
	if (CheckConnectionError(result))
		return false;

	if (!result.Succeeded())
	{
		p4PrintMessages(result);
		return false;
	}

	auto it = m_fileInfos.find(p4PathHash(fullPath));
	if (!it.atEnd())
		m_fileInfos.remove(it);

	return true;
}

bool CSourceControlP4::IsAvailable()
{
	CScopedMutex m(m_mutex);
	return EnsureConnected();
}

ESourceControlStatus CSourceControlP4::SetOnline(bool online)
{
	CScopedMutex m(m_mutex);
	if (!online)
	{
		if (!m_offline)
		{
			m_offline = true;
			m_connected = false;
			MsgInfo("* Source control: p4 is offline\n");
			SetStatus(SC_STATUS_OFFLINE, nullptr);
		}
		return SC_STATUS_OFFLINE;
	}

	if (m_connected)
		return SC_STATUS_ONLINE;

	// files may be opened, submitted or reverted outside the application meanwhile
	m_offline = false;
	m_fileInfos.clear();
	m_changelists.clear();
	m_knownDirs.clear();

	if (!EnsureConnected())
		return SC_STATUS_OFFLINE;

	ReconcileOfflineFiles();
	return m_offline ? SC_STATUS_OFFLINE : SC_STATUS_ONLINE;
}

void CSourceControlP4::CheckoutDir(EqStringRef fullPath)
{
	CScopedMutex m(m_mutex);
	if (!EnsureConnected() || !IsUnderClientRoot(fullPath))
		return;

	const EqString dirPath(fullPath.TrimChar(CORRECT_PATH_SEPARATOR, false, true));
	const EqString dirWildcard(p4QuoteArg(EqString::Format("%s%c...", dirPath.ToCString(), CORRECT_PATH_SEPARATOR)));

	P4Result fstatResult;
	RunCommand(EqString::Format("fstat %s", dirWildcard.ToCString()), fstatResult);
	if (CheckConnectionError(fstatResult))
		return;

	const int change = EnsureChangelist(GetCurrentChangelistDesc());
	if (change <= 0)
		return;

	struct DirFile
	{
		EqString	path;
		P4FileInfo	info;
	};
	Array<DirFile> dirFiles{ PP_SL };

	// records start with 'depotFile'
	const P4Field* clientFile = nullptr;
	const P4Field* action = nullptr;
	const P4Field* actionChange = nullptr;
	const P4Field* headAction = nullptr;
	auto flushRecord = [&]() {
		if (clientFile)
		{
			DirFile& file = dirFiles.append();
			file.path = clientFile->value;
			file.info = p4FileInfoFromRecord(action, actionChange, headAction);
		}
		clientFile = action = actionChange = headAction = nullptr;
	};

	for (const P4Field& field : fstatResult.fields)
	{
		if (!field.key.Compare("depotFile"))
			flushRecord();
		else if (!field.key.Compare("clientFile"))
			clientFile = &field;
		else if (!field.key.Compare("action"))
			action = &field;
		else if (!field.key.Compare("change"))
			actionChange = &field;
		else if (!field.key.Compare("headAction"))
			headAction = &field;
	}
	flushRecord();

	bool needEdit = false;
	bool needReopen = false;
	for (const DirFile& file : dirFiles)
	{
		if (file.info.state == P4_FILE_SYNCED)
			needEdit = true;
		else if (file.info.state >= P4_FILE_OPENED_EDIT && file.info.change != change)
			needReopen = true;
	}

	bool edited = false;
	if (needEdit)
	{
		P4Result editResult;
		edited = RunChangelistCommand("edit", dirWildcard, editResult);
		if (!edited)
			p4PrintMessages(editResult);
	}

	bool reopened = false;
	if (needReopen)
	{
		P4Result reopenResult;
		reopened = RunChangelistCommand("reopen", dirWildcard, reopenResult);
		if (!reopened)
			p4PrintMessages(reopenResult);
	}

	// states stored before are outdated, files missing in the listing are not in the depot
	++m_cacheGeneration;

	int numCheckedOut = 0;
	for (const DirFile& file : dirFiles)
	{
		P4FileInfo info = file.info;
		if (info.state == P4_FILE_SYNCED && edited)
		{
			info.state = P4_FILE_OPENED_EDIT;
			info.change = change;
			++numCheckedOut;
		}
		else if (info.state >= P4_FILE_OPENED_EDIT && reopened)
		{
			info.change = change;
		}

		// a file failed to check out is asked again when it is written
		if (info.state == P4_FILE_SYNCED)
			continue;

		SetFileInfo(file.path, info.state, info.change);
	}

	P4KnownDir* knownDir = nullptr;
	for (P4KnownDir& dir : m_knownDirs)
	{
		if (!dir.path.CompareCaseIns(dirPath))
		{
			knownDir = &dir;
			break;
		}
	}

	if (!knownDir)
	{
		knownDir = &m_knownDirs.append();
		knownDir->path = dirPath;
	}
	knownDir->generation = m_cacheGeneration;

	DevMsg(DEVMSG_FS, "p4: checked out %d of %d depot files in '%s'\n", numCheckedOut, dirFiles.numElem(), dirPath.ToCString());
}

// one fstat, edit and reopen for the file list instead of the queries per written file
void CSourceControlP4::PrepareFilesWrite(ArrayCRef<EqString> fullPaths, ESourceControlFileType fileType)
{
	CScopedMutex m(m_mutex);

	// offline writes are handled per file
	if (EnsureConnected())
		PrepareConnectedFilesWrite(fullPaths, fileType);
}

void CSourceControlP4::PrepareConnectedFilesWrite(ArrayCRef<EqString> fullPaths, ESourceControlFileType fileType)
{
	Array<EqString> clientPaths(PP_SL);
	EqString fileList;
	for (const EqString& fullPath : fullPaths)
	{
		if (!IsUnderClientRoot(fullPath))
			continue;

		clientPaths.append(fullPath);
		fileList.Append(fullPath);
		fileList.Append('\n');
	}

	if (!clientPaths.numElem())
		return;

	// file names are read from stdin, missing files are reported as messages
	P4Result fstatResult;
	RunCommand("-x - fstat", fstatResult, fileList);
	if (CheckConnectionError(fstatResult))
		return;

	const int change = EnsureChangelist(GetCurrentChangelistDesc());
	if (change <= 0)
		return;

	// files without a record are not in the depot
	for (const EqString& fullPath : clientPaths)
		SetFileInfo(fullPath, P4_FILE_NOT_IN_DEPOT, -1, true);

	EqString editList;
	EqString reopenList;
	Array<EqString> reopenPaths(PP_SL);

	// records start with 'depotFile'
	const P4Field* clientFile = nullptr;
	const P4Field* action = nullptr;
	const P4Field* actionChange = nullptr;
	const P4Field* headAction = nullptr;
	auto flushRecord = [&]() {
		if (clientFile)
		{
			const P4FileInfo info = p4FileInfoFromRecord(action, actionChange, headAction);
			const EqString& path = clientFile->value;
			switch (info.state)
			{
				case P4_FILE_SYNCED:
					editList.Append(path);
					editList.Append('\n');
					SetFileInfo(path, info.state, info.change, true);
					break;
				case P4_FILE_OPENED_EDIT:
				case P4_FILE_OPENED_ADD:
					SetFileInfo(path, info.state, info.change, true);
					if (GetScopeChangelistDesc().Length() && info.change != change)
					{
						reopenList.Append(path);
						reopenList.Append('\n');
						reopenPaths.append(path);
					}
					break;
				case P4_FILE_NOT_IN_DEPOT:
					// deleted at head revision, stored above
					break;
				default:
					// deleted files are handled when they are written
					m_fileInfos.remove(p4PathHash(path));
					break;
			}
		}
		clientFile = action = actionChange = headAction = nullptr;
	};

	for (const P4Field& field : fstatResult.fields)
	{
		if (!field.key.Compare("depotFile"))
			flushRecord();
		else if (!field.key.Compare("clientFile"))
			clientFile = &field;
		else if (!field.key.Compare("action"))
			action = &field;
		else if (!field.key.Compare("change"))
			actionChange = &field;
		else if (!field.key.Compare("headAction"))
			headAction = &field;
	}
	flushRecord();

	// files failed to check out stay read-only and are asked again when they are written
	int numCheckedOut = 0;
	if (editList.Length())
	{
		P4Result editResult;
		if (!RunChangelistCommand(p4TypedCommand("-x - edit", fileType), "", editResult, editList))
			p4PrintMessages(editResult);

		for (const P4Field& field : editResult.fields)
		{
			if (field.key.Compare("clientFile"))
				continue;

			SetFileInfo(field.value, P4_FILE_OPENED_EDIT, change, true);
			++numCheckedOut;
		}
	}

	if (reopenList.Length())
	{
		P4Result reopenResult;
		if (RunChangelistCommand(p4TypedCommand("-x - reopen", fileType), "", reopenResult, reopenList))
		{
			for (const EqString& path : reopenPaths)
				SetFileInfo(path, GetCachedFileInfo(path).state, change, true);
		}
		else
		{
			p4PrintMessages(reopenResult);
		}
	}

	// the files are written before the scope is popped, unchanged ones leave the changelist
	for (const EqString& fullPath : clientPaths)
	{
		if (GetCachedFileInfo(fullPath).state == P4_FILE_OPENED_EDIT)
			DeferScopeRevertUnchanged(fullPath);
	}

	DevMsg(DEVMSG_FS, "p4: prepared %d files, checked out %d\n", clientPaths.numElem(), numCheckedOut);
}

// asks the states of the queued files FinishConnectedFileWrite left unknown with one fstat and
// checks out the ones that are in the depot
void CSourceControlP4::ResolveCreatedFiles(ArrayCRef<EqString> fullPaths, ESourceControlFileType fileType)
{
	Array<EqString> unknownPaths(PP_SL);
	for (const EqString& fullPath : fullPaths)
	{
		if (GetCachedFileInfo(fullPath).state == P4_FILE_UNKNOWN)
			unknownPaths.append(fullPath);
	}

	if (!unknownPaths.numElem())
		return;

	PrepareConnectedFilesWrite(unknownPaths, fileType);

	// files opened for delete stay unknown
	for (const EqString& fullPath : unknownPaths)
	{
		if (m_offline)
			return;

		if (GetCachedFileInfo(fullPath).state != P4_FILE_UNKNOWN)
			continue;

		const P4FileInfo info = QueryFileInfo(fullPath);
		if (info.state == P4_FILE_OPENED_DELETE && OpenForEdit(fullPath, info, fileType))
			DeferScopeRevertUnchanged(fullPath);
	}
}

// adds files queued by a changelist scope with one command
void CSourceControlP4::AddFiles(ArrayCRef<EqString> fullPaths, ESourceControlFileType fileType)
{
	CScopedMutex m(m_mutex);
	if (!fullPaths.numElem())
		return;

	if (EnsureConnected())
		ResolveCreatedFiles(fullPaths, fileType);

	// files of the depot are opened for edit instead
	Array<EqString> addPaths(PP_SL);
	EqString fileList;
	for (const EqString& fullPath : fullPaths)
	{
		if (GetCachedFileInfo(fullPath).state != P4_FILE_NOT_IN_DEPOT)
			continue;

		addPaths.append(fullPath);
		fileList.Append(fullPath);
		fileList.Append('\n');
	}

	// file names are read from stdin
	P4Result result;
	if (!m_offline && addPaths.numElem())
		RunChangelistCommand(p4TypedCommand("-x - add", fileType), "", result, fileList);

	if (m_offline)
	{
		for (const EqString& fullPath : fullPaths)
			TrackOfflineFile(fullPath);
		return;
	}

	if (!addPaths.numElem())
		return;

	const int change = EnsureChangelist(GetCurrentChangelistDesc());

	// files not reported are asked again when they are written
	for (const EqString& fullPath : addPaths)
	{
		auto it = m_fileInfos.find(p4PathHash(fullPath));
		if (!it.atEnd())
			m_fileInfos.remove(it);
	}

	int numAdded = 0;
	for (const P4Field& field : result.fields)
	{
		if (field.key.Compare("clientFile"))
			continue;

		SetFileInfo(field.value, P4_FILE_OPENED_ADD, change);
		++numAdded;
	}

	// 'info: <path> - ignored file can't be added.', '<path> - file(s) not in client view.'
	for (const EqString& message : result.messages)
	{
		int ignoredPos = message.Find(" - ignored file", true);
		if (ignoredPos == -1)
			ignoredPos = message.Find(" - file(s) not in client view", true);

		const int pathStart = message.Find(": ", true);
		if (ignoredPos != -1 && pathStart != -1 && pathStart < ignoredPos)
		{
			SetFileInfo(message.Mid(pathStart + 2, ignoredPos - pathStart - 2), P4_FILE_IGNORED, -1);
			continue;
		}

		if (!message.Left(6).Compare("error:") || !message.Left(8).Compare("warning:"))
			MsgWarning("p4: %s\n", message.ToCString());
	}

	DevMsg(DEVMSG_FS, "p4: added %d of %d files\n", numAdded, addPaths.numElem());
}

// reverts files of a changelist scope that were checked out and written without changes
void CSourceControlP4::RevertUnchangedFiles(ArrayCRef<EqString> fullPaths)
{
	CScopedMutex m(m_mutex);
	if (!fullPaths.numElem() || !EnsureConnected())
		return;

	EqString fileList;
	for (const EqString& fullPath : fullPaths)
	{
		fileList.Append(fullPath);
		fileList.Append('\n');
	}

	// changed files are left opened and not reported
	P4Result result;
	RunCommand("-x - revert -a", result, fileList);
	if (CheckConnectionError(result))
		return;

	// records of reverted files: depotFile, clientFile (local path), oldAction, action 'reverted'
	int numReverted = 0;
	for (const P4Field& field : result.fields)
	{
		if (field.key.Compare("clientFile"))
			continue;

		SetFileInfo(field.value, P4_FILE_SYNCED, -1);
		++numReverted;
	}

	// warnings are files reverted outside the application meanwhile
	for (const EqString& message : result.messages)
	{
		if (!message.Left(6).Compare("error:"))
			MsgWarning("p4: %s\n", message.ToCString());
	}

	DevMsg(DEVMSG_FS, "p4: reverted %d unchanged of %d checked out files\n", numReverted, fullPaths.numElem());
}

// deletes files removed inside a changelist scope, their workspace files are already removed
void CSourceControlP4::RemoveFiles(ArrayCRef<EqString> fullPaths)
{
	CScopedMutex m(m_mutex);
	if (!fullPaths.numElem())
		return;

	if (!EnsureConnected())
	{
		for (const EqString& fullPath : fullPaths)
			TrackOfflineFile(fullPath);
		return;
	}

	// opened files are reverted first, files opened for add are not in the depot
	EqString revertList;
	EqString deleteList;
	for (const EqString& fullPath : fullPaths)
	{
		const EP4FileState state = GetCachedFileInfo(fullPath).state;
		if (state == P4_FILE_OPENED_ADD || state == P4_FILE_OPENED_EDIT)
		{
			revertList.Append(fullPath);
			revertList.Append('\n');
		}

		if (state == P4_FILE_SYNCED || state == P4_FILE_OPENED_EDIT)
		{
			deleteList.Append(fullPath);
			deleteList.Append('\n');
		}
	}

	P4Result revertResult;
	if (revertList.Length())
		RunCommand("-x - revert -k", revertResult, revertList);

	P4Result deleteResult;
	if (!m_offline && deleteList.Length())
		RunChangelistCommand("-x - delete", "", deleteResult, deleteList);

	if (m_offline)
	{
		for (const EqString& fullPath : fullPaths)
			TrackOfflineFile(fullPath);
		return;
	}

	// files not reported are asked again when they are written
	for (const EqString& fullPath : fullPaths)
	{
		auto it = m_fileInfos.find(p4PathHash(fullPath));
		if (!it.atEnd())
			m_fileInfos.remove(it);
	}

	const int change = EnsureChangelist(GetCurrentChangelistDesc());

	int numDeleted = 0;
	for (const P4Field& field : deleteResult.fields)
	{
		if (field.key.Compare("clientFile"))
			continue;

		SetFileInfo(field.value, P4_FILE_OPENED_DELETE, change);
		++numDeleted;
	}

	p4PrintMessages(revertResult);
	for (const EqString& message : deleteResult.messages)
	{
		if (!message.Left(6).Compare("error:") || !message.Left(8).Compare("warning:"))
			MsgWarning("p4: %s\n", message.ToCString());
	}

	DevMsg(DEVMSG_FS, "p4: deleted %d of %d removed files\n", numDeleted, fullPaths.numElem());
}

void CSourceControlP4::PrepareFileWrite(EqStringRef fullPath, ESourceControlFileType fileType)
{
	CScopedMutex m(m_mutex);
	if (EnsureConnected())
		PrepareConnectedFileWrite(fullPath, fileType);

	// the server went away while the file was checked out
	if (m_offline)
		PrepareOfflineFileWrite(fullPath);
}

void CSourceControlP4::PrepareConnectedFileWrite(EqStringRef fullPath, ESourceControlFileType fileType)
{
	if (!IsUnderClientRoot(fullPath))
		return;

	const int fileAccess = p4GetFileAccess(fullPath);

	// missing files are added or checked out by FinishFileWrite
	if (fileAccess == -1)
		return;

	P4FileInfo info = GetCachedFileInfo(fullPath);

	// a read-only file can be reverted outside the application, never trust the cache for it
	const bool trustCache = (fileAccess == 1) && info.state != P4_FILE_UNKNOWN && info.state != P4_FILE_SYNCED;
	if (!trustCache)
		info = QueryFileInfo(fullPath);

	switch (info.state)
	{
		case P4_FILE_SYNCED:
		case P4_FILE_OPENED_DELETE:
			OpenForEdit(fullPath, info, fileType);
			break;
		case P4_FILE_OPENED_EDIT:
		case P4_FILE_OPENED_ADD:
			ReopenToCurrentChangelist(fullPath, info, fileType);
			break;
		case P4_FILE_NOT_IN_DEPOT:
			// existing file the application writes, ignored files are cached once 'p4 add' rejects them
			AddNewFile(fullPath, fileType);
			break;
		default:
			break;
	}

	// the file is written before the scope is popped, an unchanged one leaves the changelist
	if (GetCachedFileInfo(fullPath).state == P4_FILE_OPENED_EDIT)
		DeferScopeRevertUnchanged(fullPath);
}

void CSourceControlP4::FinishFileWrite(EqStringRef fullPath, ESourceControlFileType fileType)
{
	CScopedMutex m(m_mutex);
	if (EnsureConnected())
		FinishConnectedFileWrite(fullPath, fileType);

	if (m_offline)
		TrackOfflineFile(fullPath);
}

void CSourceControlP4::FinishConnectedFileWrite(EqStringRef fullPath, ESourceControlFileType fileType)
{
	if (!IsUnderClientRoot(fullPath))
		return;

	// a file removed in this scope and written again stays in the depot
	CancelScopeRemove(fullPath);

	// a file created inside a scope is asked with its other files when the scope is popped
	// (ResolveCreatedFiles), unless the state is known
	if (m_addNewFiles && !GetCachedFileInfo(fullPath).prepared && !FindKnownDir(fullPath) && DeferScopeAdd(fullPath, fileType))
	{
		m_fileInfos.remove(p4PathHash(fullPath));
		return;
	}

	// the file did not exist before, a cached state is outdated unless its directory is checked out
	const P4FileInfo info = GetFileInfo(fullPath);
	switch (info.state)
	{
		case P4_FILE_NOT_IN_DEPOT:
			AddNewFile(fullPath, fileType);
			break;
		case P4_FILE_SYNCED:
		case P4_FILE_OPENED_DELETE:
			OpenForEdit(fullPath, info, fileType);
			break;
		case P4_FILE_OPENED_EDIT:
		case P4_FILE_OPENED_ADD:
			ReopenToCurrentChangelist(fullPath, info, fileType);
			break;
		default:
			break;
	}

	if (GetCachedFileInfo(fullPath).state == P4_FILE_OPENED_EDIT)
		DeferScopeRevertUnchanged(fullPath);
}

bool CSourceControlP4::IsDepotFile(EqStringRef fullPath)
{
	CScopedMutex m(m_mutex);
	if (!EnsureConnected() || !IsUnderClientRoot(fullPath))
		return false;

	const EP4FileState state = GetFileInfo(fullPath).state;
	return state == P4_FILE_SYNCED || state == P4_FILE_OPENED_EDIT || state == P4_FILE_OPENED_DELETE;
}

bool CSourceControlP4::RemoveFile(EqStringRef fullPath)
{
	CScopedMutex m(m_mutex);
	if (EnsureConnected())
	{
		if (RemoveConnectedFile(fullPath))
			return true;
	}

	// removed by the caller, a read-only file can not be removed on Windows
	if (m_offline && IsUnderClientRoot(fullPath))
	{
		p4MakeWritable(fullPath);
		TrackOfflineFile(fullPath);
	}

	return false;
}

bool CSourceControlP4::RemoveConnectedFile(EqStringRef fullPath)
{
	if (!IsUnderClientRoot(fullPath))
		return false;

	// a file removed before its scope is popped must not be added or reverted
	CancelScopeFile(fullPath);

	const P4FileInfo info = GetFileInfo(fullPath);

	// inside a scope the caller removes the file, it is deleted with the other files of the scope
	const bool inDepotOrOpened = info.state == P4_FILE_SYNCED || info.state == P4_FILE_OPENED_EDIT || info.state == P4_FILE_OPENED_ADD;
	if (inDepotOrOpened && DeferScopeRemove(fullPath))
	{
		p4MakeWritable(fullPath);
		return false;
	}

	switch (info.state)
	{
		case P4_FILE_OPENED_ADD:
			// not in depot yet, file is removed without source control
			RevertKeepFile(fullPath);
			return false;
		case P4_FILE_OPENED_EDIT:
			if (!RevertKeepFile(fullPath))
				return false;
			break;
		case P4_FILE_SYNCED:
			break;
		default:
			return false;
	}

	P4Result result;
	if (!RunChangelistCommand("delete", p4QuoteArg(fullPath), result))
	{
		p4PrintMessages(result);
		MsgWarning("p4: can not delete '%s'\n", fullPath.ToCString());
		return false;
	}

	SetFileInfo(fullPath, P4_FILE_OPENED_DELETE, EnsureChangelist(GetCurrentChangelistDesc()));
	DevMsg(DEVMSG_FS, "p4: deleted '%s'\n", fullPath.ToCString());

	// 'p4 delete' removes the workspace file, let the caller remove it otherwise
	return p4GetFileAccess(fullPath) == -1;
}

bool CSourceControlP4::RenameFile(EqStringRef oldFullPath, EqStringRef newFullPath)
{
	CScopedMutex m(m_mutex);
	if (EnsureConnected())
	{
		if (RenameConnectedFile(oldFullPath, newFullPath))
			return true;
	}

	// renamed by the caller, the new file is tracked by FinishFileWrite
	if (m_offline)
		TrackOfflineFile(oldFullPath);

	return false;
}

bool CSourceControlP4::RenameConnectedFile(EqStringRef oldFullPath, EqStringRef newFullPath)
{
	if (!IsUnderClientRoot(oldFullPath) || !IsUnderClientRoot(newFullPath))
		return false;

	P4FileInfo info = GetFileInfo(oldFullPath);
	switch (info.state)
	{
		case P4_FILE_SYNCED:
			// 'p4 move' needs the file opened for edit
			if (!OpenForEdit(oldFullPath, info, SC_FILETYPE_AUTO))
				return false;
			break;
		case P4_FILE_OPENED_EDIT:
		case P4_FILE_OPENED_ADD:
			break;
		default:
			// renamed without source control, the new file is added by the caller
			CancelScopeFile(oldFullPath);
			return false;
	}

	P4Result result;
	const EqString fileArgs = EqString::Format("%s %s", p4QuoteArg(oldFullPath).ToCString(), p4QuoteArg(newFullPath).ToCString());
	if (!RunChangelistCommand("move", fileArgs, result))
	{
		p4PrintMessages(result);
		MsgWarning("p4: can not move '%s' to '%s'\n", oldFullPath.ToCString(), newFullPath.ToCString());
		return false;
	}

	const int change = EnsureChangelist(GetCurrentChangelistDesc());
	SetFileInfo(oldFullPath, P4_FILE_OPENED_DELETE, change);
	SetFileInfo(newFullPath, P4_FILE_OPENED_ADD, change);
	DevMsg(DEVMSG_FS, "p4: moved '%s' to '%s'\n", oldFullPath.ToCString(), newFullPath.ToCString());

	return true;
}

void CSourceControlP4::ResetCache()
{
	CScopedMutex m(m_mutex);
	m_fileInfos.clear();
	m_changelists.clear();
	m_knownDirs.clear();
}

void CSourceControlP4::PrintStatus() const
{
	CScopedMutex m(m_mutex);

	Msg("Source control: p4%s\n", m_offline ? " (offline)" : (m_connected ? "" : " (not connected yet)"));
	if (m_connected)
	{
		Msg("  client: %s, user: %s\n", m_clientName.ToCString(), m_userName.ToCString());
		Msg("  client root: %s\n", m_clientRoot.Length() ? m_clientRoot.ToCString() : "(any)");
	}
	Msg("  default changelist: '%s'\n", m_defaultChangelistDesc.ToCString());
	Msg("  executable: %s\n", m_executable.Length() ? m_executable.ToCString() : "(not resolved yet)");
	Msg("  add new files: %s\n", m_addNewFiles ? "yes" : "no");
	Msg("  timeouts: connect %d s, commands %d s\n", m_connectTimeout, m_commandTimeout);
	Msg("  files written offline: %d\n", m_offlineFiles.size());
	Msg("  cached files: %d, changelists: %d, checked out directories: %d\n", m_fileInfos.size(), m_changelists.size(), m_knownDirs.numElem());
	for (const P4KnownDir& dir : m_knownDirs)
		Msg("    %s\n", dir.path.ToCString());
}

#endif // ENABLE_SOURCE_CONTROL
