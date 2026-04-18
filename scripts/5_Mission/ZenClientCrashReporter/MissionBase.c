modded class MissionBase
{
	private ref ZenCrashReporter m_ZenCrashReporter;

	override void AfterLoadZenConfig()
	{
		super.AfterLoadZenConfig();
		
		m_ZenCrashReporter = new ZenCrashReporter();
	}
	
	void DestroyZenCrashReporter()
	{
		m_ZenCrashReporter = null;
	}
}