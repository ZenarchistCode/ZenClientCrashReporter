modded class MissionGameplay 
{
	override void RegisterZenClientOptions()
	{
		super.RegisterZenClientOptions();
		
		ZenOptions.AddBoolSetting("ZEN", "EnableCrashReports", "#STR_ModCrashReporter2", false, "#STR_ModCrashReporter3", "#options_controls_disabled", "#options_controls_enabled", 998);
	}
}