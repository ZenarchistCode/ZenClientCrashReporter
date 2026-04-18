ref ZenClientCrashReporterConfig g_ZenClientCrashReporterConfig;

static ZenClientCrashReporterConfig GetZenClientCrashReporterConfig()
{
	if (!g_ZenClientCrashReporterConfig) 
		g_ZenClientCrashReporterConfig = ZenClientCrashReporterConfig.Cast(GetZenConfigRegister().RegisterConfig(ZenClientCrashReporterConfig));
	
	return g_ZenClientCrashReporterConfig;
}

modded class ZenConfigRegister
{
	override void RegisterPreload()
	{
		super.RegisterPreload(); 
		RegisterType(ZenClientCrashReporterConfig);
	}
}

class ZenClientCrashReporterConfig: ZenConfigBase
{
	override string    	GetCurrentVersion()   	{ return "1.29.1"; }
	override string 	GetFolderName()    		{ return "Utilities"; }
	override bool 		ShouldLoadOnServer() 	{ return true; }
	override bool 		IsServerOnlyConfig() 	{ return true; }
	
	// -------------------------
	// CONFIG VARIABLES
	// -------------------------
	override void OnRegistered()
	{
		g_ZenClientCrashReporterConfig = this;
	}
	
	bool EnableClientReports;
	int MaxDays;
	ref array<string> IgnorePlayerIDs;
	ref array<string> SuppressMatches;
	
	override void SetDefaults()
	{
		EnableClientReports = false;
		MaxDays = 1;
		IgnorePlayerIDs = new array<string>;
		IgnorePlayerIDs.Insert("BattlEyeIDs");
		SuppressMatches = new array<string>;
	}
	
	bool ShouldIgnorePlayer(string id)
	{
		return IgnorePlayerIDs.Find(id) != -1;
	}
	
	override bool ReadJson(string path, out string err)
	{
		return JsonFileLoader<ZenClientCrashReporterConfig>.LoadFile(path, this, err);
	}

	override bool WriteJson(string path, out string err)
	{
		return JsonFileLoader<ZenClientCrashReporterConfig>.SaveFile(path, this, err);
	}
}

// 5_mission scope gets regenerated on game login, so we need to store this here in 3_game or it gets reset.
static bool ZEN_CRASH_REPORTER_HAS_INIT;