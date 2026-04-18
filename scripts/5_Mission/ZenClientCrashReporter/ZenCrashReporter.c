/*

This class will read through all the client-side crash log files when the player logs in to the server.

It will ignore any files which are not relevant to the server IP we're connected to, and if the player 
has disabled crash reporting (it is disabled by default) then it will do nothing at all. 

It will also ignore any files which are older than X days old based on your JSON config settings, and in
the JSON settings you can disable the mod to stop receiving reports (or add player IDs to the ignore list).

If the player has enabled crash reporting, this code will search the crash log files for relevant data,
strip it of duplicate crash logs, and then RPC is to the server upon login while maintaining reasonable 
file sizes between RPCs via chunking.

*/
class ZenCrashReporter
{
	//! CLIENT
	const string ARCHIVE_DIR = "$profile:ZenCrashReporterLogs";
	string m_ServerIP;
	bool m_DumpProfileRootDone;
	ref array<string> m_CrashLogs;
	ref array<string> m_SuppressLogs;
	ref map<string, bool> m_SeenStackTraces;
	
	void ZenCrashReporter()
	{
		GetRPCManager().AddRPC(ZEN_RPC, "RPC_ReceiveClientCrashLogs", this, SingleplayerExecutionType.Server);
		GetRPCManager().AddRPC(ZEN_RPC, "RPC_ReceiveRequestForClientLogs", this, SingleplayerExecutionType.Client);
		
		if (g_Game && g_Game.IsClient())
		{
			ZMPrint("[ZenCrashReport] Client init.");
		}
			
		if (g_Game && g_Game.IsDedicatedServer())
		{
			ZMPrint("[ZenCrashReport] Server init.");
			m_PendingCrashLogs = new map<string, ref array<string>>;
		}
	}
	
	void ~ZenCrashReporter()
	{
		ZMPrint("[ZenCrashReporter] Destroyed.");
	}
	
	void CheckLogs(int maxDays = 1)
	{
		ZMPrint("[ZenCrashReport] Checking for relevant logs over the past " + maxDays + " days.");
		
		GetCLIParam("connect", m_ServerIP);
		
		if (!ZenOptions.GetBool("ZENCR.EnableCrashReports", false))
		{
			ZMPrint("[ZenCrashReport] Disabled.");
			return;
		}
		
		if (!m_CrashLogs)
			m_CrashLogs = new array<string>;

		if (!m_SeenStackTraces)
			m_SeenStackTraces = new map<string, bool>;
		
		CheckCrashLogs(maxDays);
		
		// Flag this file as a crash reporter file for future reference
		if (!ZEN_CRASH_REPORTER_HAS_INIT)
		{
			Error("ZenClientCrashReporter=enabled,server=" + m_ServerIP + ",\n\nIGNORE THIS ERROR! IT'S NOT A REAL ERROR, just a way for me to flag this file as relevant.\n\n");
			ZEN_CRASH_REPORTER_HAS_INIT = true;
		}
	}
	
	void CheckCrashLogs(int maxDays)
	{
		// Scan through all .log files in /profiles/ folder.
		
		if (m_DumpProfileRootDone)
			return;
		
		m_DumpProfileRootDone = true;

		Print("[ZenCrashReporter] Scanning $profile: root...");

		string fileName;
		FileAttr attr;

		FindFileHandle h = FindFile("$profile:*", fileName, attr, FindFileFlags.ALL);
		if (h == 0)
		{
			h = FindFile("$profile:*.*", fileName, attr, FindFileFlags.ALL);
		}

		if (h == 0)
		{
			Print("[ZenCrashReporter] FindFile found nothing in $profile: (check pattern)");
			return;
		}
		
		int y, m, d;
		GetYearMonthDay(y, m, d);
		int todayDays = ZenGameFunctions.DaysFromCivil(y, m, d);

		int filesDumped = 0;

		// Process FIRST match (FindFile already outputs the first file)
		if (attr != FileAttr.DIRECTORY && fileName.Contains(".log") && fileName.Contains("crash"))
		{
			if (IsNewEnoughByFileName(fileName, todayDays, maxDays))
			{
				if (ZenCrashReporter_DumpFileLines(fileName))
				{
					filesDumped++;
				}
			}
		}

		// Then iterate the rest
		while (FindNextFile(h, fileName, attr))
		{
			if (attr != FileAttr.DIRECTORY && fileName.Contains(".log") && fileName.Contains("crash"))
			{
				if (!IsNewEnoughByFileName(fileName, todayDays, maxDays))
					continue;
				
				if (!ZenCrashReporter_DumpFileLines(fileName))
					continue;
				
				filesDumped++;
			}
		}

		CloseFindFile(h);
		Print("[ZenCrashReporter] Done. Files dumped: " + filesDumped);
		
		SendCrashLogsToServer();
	}
	
	bool ZenCrashReporter_DumpFileLines(string relName)
	{
		string fullPath = "$profile:" + relName;

		//Print("========== [ZenCrashReporter] LOG FILE FOUND: " + relName + " ==========");

		FileHandle fh = OpenFile(fullPath, FileMode.READ);
		if (fh == 0)
		{
			//Print("[ZenCrashReporter::Dump] Cannot open (READ): " + fullPath);
			return false;
		}

		bool isRelevantFile = false;
		
		string line;
		int lineCount = 0;

		while (FGets(fh, line) != -1)
		{
			if (line.Contains("ZenClientCrashReporter=enabled") && line.Contains("server=" + m_ServerIP))
			{
				isRelevantFile = true;
				Print("[ZenCrashReporter::Dump] Found relevant crashlog file: " + relName);
				break;
			}
		}
		
		CloseFile(fh);
		
		if (isRelevantFile)
		{
			ProcessFile(relName);
		}
		
		return true;
	}
	
	void ProcessFile(string relName)
	{
		string fullPath = "$profile:" + relName;
	
		FileHandle fh = OpenFile(fullPath, FileMode.READ);
		if (fh == 0)
		{
			Print("[ZenCrashReporter::ProcessFile] Cannot open (READ): " + fullPath);
			return;
		}
	
		bool seenHeader = false;
		bool inBlock = false;
		bool ignoreBlock = false;
		bool skipHeaderLine = false;
		bool sawMarkerBlock = false;
		bool sawRealCrashBlock = false; // any non-marker crash block (even if duplicate)
	
		ref array<string> sb = new array<string>;
		string line;
		int r;
	
		while (true)
		{
			r = FGets(fh, line);
			if (r == -1)
				break;
	
			string t = line;
			t.Trim();
	
			// Wait for "Log ... started at ..."
			if (!seenHeader)
			{
				if (t.Contains(".log started at"))
					seenHeader = true;
	
				continue;
			}
	
			// Start of a crash block
			if (t == "------------------------------------")
			{
				inBlock = true;
				ignoreBlock = false;
				skipHeaderLine = true;
				sb.Clear();
				continue;
			}
	
			if (!inBlock)
				continue;
	
			// Detect marker block
			if (t.Contains("ZenClientCrashReporter=enabled") && t.Contains("server=" + m_ServerIP))
			{
				sawMarkerBlock = true;
				ignoreBlock = true;
				sb.Clear();
				continue;
			}
	
			// End of block
			if (t.Contains("Runtime mode"))
			{
				inBlock = false;
	
				if (!ignoreBlock && sb.Count() > 0)
				{
					sawRealCrashBlock = true;
				
					// Suppress unwanted crashes (from config list)
					if (CrashBlockSuppressed(sb))
					{
						sb.Clear();
						continue;
					}
				
					// Dedupe
					if (!IsDuplicateByStackTrace(sb))
						AppendCrashBlock(sb);
				}
	
				sb.Clear();
				continue;
			}
	
			if (ignoreBlock)
				continue;
	
			// Skip the "PC-NAME, 01.01 2026 19:51:45" etc line
			if (skipHeaderLine)
			{
				if (t == "")
					continue;
	
				if (ZenGameFunctions.CountInString(t, ",") == 1 && ZenGameFunctions.CountInString(t, " ") == 3 && ZenGameFunctions.CountInString(t, ":") == 2)
				{
					skipHeaderLine = false;
					continue;
				}
	
				skipHeaderLine = false;
			}
	
			if (t != "")
				sb.Insert(t);
		}
	
		CloseFile(fh);
	
		// If this file ONLY contains the marker crash block, delete it.
		if (sawMarkerBlock && !sawRealCrashBlock)
		{
			if (!DeleteFile(fullPath))
			{
				Print("[ZenCrashReporter] WARNING: Failed to delete marker-only crash log: " + fullPath);
				ArchiveProfileFile(relName);
			}
	
			return;
		}
	
		ArchiveProfileFile(relName);
	}
	
	bool IsNewEnoughByFileName(string fileName, int todayDays, int keepDays = 0)
	{
		// keepDays == 0 means "no limit"
		if (keepDays <= 0)
			return true;
	
		int y, m, d;
		if (!ZenGameFunctions.ParseDateFromVanillaProfileName(fileName, y, m, d))
			return false; // can't parse => probably not the droids we're looking for
	
		int fileDays = ZenGameFunctions.DaysFromCivil(y, m, d);
		int ageDays = todayDays - fileDays;
	
		if (ageDays < 0)
			return false; // don't parse files from the future - dealing with the present is hard enough
	
		return ageDays <= keepDays;
	}
	
	bool LineMatchesSuppress(string line)
	{
		if (!m_SuppressLogs || m_SuppressLogs.Count() == 0)
			return false;
	
		string l = line;
		l.ToLower();
	
		for (int i = 0; i < m_SuppressLogs.Count(); i++)
		{
			string p = m_SuppressLogs.Get(i);
			p.Trim();
			if (p == "")
				continue;
	
			p.ToLower();
			if (l.Contains(p))
				return true;
		}
	
		return false;
	}
	
	bool CrashBlockSuppressed(array<string> crashBlock)
	{
		for (int i = 0; i < crashBlock.Count(); i++)
		{
			if (LineMatchesSuppress(crashBlock.Get(i)))
				return true;
		}
		
		return false;
	}

	string BuildStackTraceKey(array<string> crashBlock)
	{
		int i;
	
		// Base identity (stable across minor stack differences)
		string msg = "";
		string cls = "";
		string fn  = "";
	
		for (i = 0; i < crashBlock.Count(); i++)
		{
			string t = crashBlock.Get(i);
			t.Trim();
			if (t == "")
				continue;
	
			string low = t;
			low.ToLower();
	
			if (cls == "" && low.Length() >= 6 && low.Substring(0, 6) == "class:")
			{
				cls = low;
				continue;
			}
	
			if (fn == "" && low.Length() >= 9 && low.Substring(0, 9) == "function:")
			{
				fn = low;
				continue;
			}
	
			// First non-empty non-meta line becomes the message
			if (msg == "" && low != "stack trace:")
				msg = low;
		}
	
		string base = msg + "|" + cls + "|" + fn;
	
		// Find stack trace start
		int start = -1;
		for (i = 0; i < crashBlock.Count(); i++)
		{
			string t2 = crashBlock.Get(i);
			t2.Trim();
	
			if (t2 == "Stack trace:" || t2.Contains("Stack trace:"))
			{
				start = i + 1;
				break;
			}
		}
	
		// No stack trace => dedupe by base only
		if (start == -1)
			return "msg|" + base;
	
		// Only take the FIRST few frames to avoid UI/engine noise causing false "uniques"
		const int MAX_FRAMES_IN_KEY = 5;
	
		string key = "stack|" + base + "|";
		int frames = 0;
	
		for (i = start; i < crashBlock.Count(); i++)
		{
			string s = crashBlock.Get(i);
			s.Trim();
			if (s == "")
				continue;
	
			string line = s;
			line.ToLower();
	
			// Remove ":<digits>" immediately before " function"
			int fnIdx = line.IndexOf(" function");
			if (fnIdx > 0)
			{
				string pre = line.Substring(0, fnIdx);
				int colon = pre.LastIndexOf(":");
			
				if (colon != -1 && colon + 1 < pre.Length())
				{
					// grab the text after the colon
					string suffix = pre.Substring(colon + 1, pre.Length() - (colon + 1));
			
					if (ZenGameFunctions.IsAllNumbers(suffix))
					{
						// Chop ":4706" out (ONLY for the dedupe key)
						line = pre.Substring(0, colon) + line.Substring(fnIdx, line.Length() - fnIdx);
					}
				}
			}
	
			line.Trim();
			if (line == "")
				continue;
	
			if (frames > 0)
				key = key + "\n";
	
			key = key + line;
			frames++;
	
			if (frames >= MAX_FRAMES_IN_KEY || key.Length() > 2048)
				break;
		}
	
		// If we somehow got no frames, fall back
		if (frames == 0)
			return "msg|" + base;
	
		return key;
	}

	bool IsDuplicateByStackTrace(array<string> crashBlock)
	{
		if (!m_SeenStackTraces)
			m_SeenStackTraces = new map<string, bool>;

		string key = BuildStackTraceKey(crashBlock);

		// If we cannot build any signature, treat as unique
		if (key == "")
			return false;

		if (m_SeenStackTraces.Contains(key))
			return true;

		m_SeenStackTraces.Set(key, true);
		return false;
	}
	
	void AppendCrashBlock(array<string> crashBlock)
	{
		for (int i = 0; i < crashBlock.Count(); i++)
			m_CrashLogs.Insert(crashBlock.Get(i));
	
		m_CrashLogs.Insert("~");
	}
	
	void ArchiveProfileFile(string relName)
	{
		string src = "$profile:" + relName;
	
		// Ensure folder exists
		MakeDirectory(ARCHIVE_DIR);
	
		string dst = ARCHIVE_DIR + "\\" + relName;
	
		// Avoid overwriting if the same filename already exists
		if (FileExist(dst))
		{
			int n = 1;
			while (n < 100 && FileExist(dst + "." + n))
				n++;
	
			dst = dst + "." + n;
		}
	
		if (!CopyFile(src, dst))
		{
			Print("[ZenCrashReporter] CopyFile failed: " + src + " -> " + dst);
			return;
		}
	
		if (!DeleteFile(src))
		{
			Print("[ZenCrashReporter] WARNING: copied but could not delete: " + src);
			return;
		}
	}

	void SendCrashLogsToServer()
	{
		if (!m_CrashLogs || m_CrashLogs.Count() == 0)
		{
			Print("[ZenCrashReporter] No relevant logs found.");
			return;
		}
	
		// Heuristic caps (robust to varying line lengths)
		const int MAX_LINES_PER_RPC = 100;
		const int MAX_CHARS_PER_RPC = 8000;
		const int MAX_LINE_LEN      = 512;
	
		int i = 0;
		int chunkIndex = 0;
	
		while (i < m_CrashLogs.Count())
		{
			ref array<string> chunk = new array<string>;
			int chars = 0;
	
			while (i < m_CrashLogs.Count())
			{
				string s = m_CrashLogs.Get(i);
				s.Trim();
	
				// per-line clamp (prevents any single crazy line from exploding payload)
				if (s.Length() > MAX_LINE_LEN)
					s = s.Substring(0, MAX_LINE_LEN);
	
				int add = s.Length() + 1;
	
				// Don't exceed caps (but always allow at least 1 line per chunk)
				if (chunk.Count() > 0)
				{
					if (chunk.Count() >= MAX_LINES_PER_RPC)
						break;
	
					if (chars + add > MAX_CHARS_PER_RPC)
						break;
				}
	
				chunk.Insert(s);
				chars += add;
				i++;
			}
	
			bool isLast = (i >= m_CrashLogs.Count());
	
			// Client -> Server: no identity needed
			GetRPCManager().SendRPC(ZEN_RPC, "RPC_ReceiveClientCrashLogs", new Param3<int, bool, array<string>>(chunkIndex, isLast, chunk), true);
			chunkIndex++;
		}
		
		Print("[ZenCrashReporter] Sent crash logs to server - chunks: " + chunkIndex);
		
		if (g_Game)
			g_Game.GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(Cleanup, 10);
	}
	
	private void Cleanup()
	{
		ZMPrint("[ZenCrashReporter] Cleaning up memory...");
		
		if (m_CrashLogs)
			m_CrashLogs.Clear();
		
		if (m_SuppressLogs)
			m_SuppressLogs.Clear();
		
		if (m_SeenStackTraces)
			m_SeenStackTraces.Clear();
		
		MissionBase mb = MissionBase.Cast(g_Game.GetMission());
		if (mb)
		{
			mb.DestroyZenCrashReporter();
		}
	}
	
	//! CLIENT RPC
	void RPC_ReceiveRequestForClientLogs(CallType type, ParamsReadContext ctx, PlayerIdentity sender, Object target)
	{
		Param3<bool, int, array<string>> data;
		if (!ctx.Read(data))
		{
			Error("[ZenCrashReporter] RPC_ReceiveRequestForClientLogs: sync data read error");
			return;
		}
		
		if (data.param1 && data.param2 > 0)
		{
			ZMPrint("[ZenCrashReporter] Received request for crash logs from server.");
			
			if (data.param3 && data.param3.Count() > 0)
			{
				if (!m_SuppressLogs)
					m_SuppressLogs = new array<string>;
				
				m_SuppressLogs.Copy(data.param3);
			}
			
			CheckLogs(data.param2);
		}
	}
	
	//! SERVER RPC
	ref map<string, ref array<string>> m_PendingCrashLogs;
	
	void RPC_ReceiveClientCrashLogs(CallType type, ParamsReadContext ctx, PlayerIdentity sender, Object target)
    {
		if (type != CallType.Server || !sender)
			return;
	
		Param3<int, bool, array<string>> data;
		if (!ctx.Read(data))
		{
			Error("[ZenCrashReporter] RPC_ReceiveClientCrashLogs: sync data read error");
			return;
		}
	
		int chunkIndex = data.param1;
		bool isLast = data.param2;
		array<string> lines = data.param3;
	
		string key = sender.GetPlainId();
	
		ref array<string> acc;
		if (!m_PendingCrashLogs.Find(key, acc))
		{
			acc = new array<string>;
			m_PendingCrashLogs.Set(key, acc);
		}
	
		// Append
		for (int i = 0; i < lines.Count(); i++)
			acc.Insert(lines.Get(i));
	
		if (isLast)
		{
			Print("[ZenCrashReporter] Received crash report from " + sender.GetName() + " chunks end at " + chunkIndex + " totalLines=" + acc.Count());
			SaveClientCrashReport(sender, acc);
			m_PendingCrashLogs.Remove(key);
		}
    }
	
	void SaveClientCrashReport(PlayerIdentity sender, array<string> lines)
	{
		if (!sender || !lines || lines.Count() == 0)
			return;
	
		string plainId = sender.GetPlainId();
		if (plainId == "")
			plainId = "unknown";
	
		// /profiles/Zenarchist/Logs/ClientCrashLogs/<plainId>/
		string folder = ZenConstants.GetLogFolder("ClientCrashLogs\\" + plainId + "\\");

		ZenGameFunctions.EnsureDirectoriesExist(folder);
	
		string stamp = ZMGetDate(true);     // e.g. 2026-01-01_17-39-37
		string filePath = folder + "crash-" + stamp + ".log";
	
		// Ensure unique name if called twice in same second
		int n = 1;
		while (FileExist(filePath) && n < 100)
		{
			filePath = folder + "crash-" + stamp + "-" + n + ".log";
			n++;
		}
	
		FileHandle fh = OpenFile(filePath, FileMode.WRITE);
		if (fh == 0)
		{
			Print("[ZenCrashReporter] Failed to write: " + filePath);
			return;
		}
	
		// Minimal header
		FPrintln(fh, "PlayerName: " + sender.GetName());
		FPrintln(fh, "PlayerID:   " + sender.GetPlainId());
		FPrintln(fh, "SavedAt:    " + ZMGetDate(false));
		FPrintln(fh, "------------------------------------");
	
		for (int i = 0; i < lines.Count(); i++)
		{
			string s = lines.Get(i);
	
			// Your block separator
			if (s == "~")
			{
				FPrintln(fh, "");
				FPrintln(fh, "------------------------------------");
				continue;
			}
	
			FPrintln(fh, s);
		}
	
		CloseFile(fh);
	
		Print("[ZenCrashReporter] Saved client crash report: " + filePath);
	}
}