/*
	(c) 2025 | ZenClientCrashReporter | Zenarchist
*/

class CfgPatches
{
	class ZenClientCrashReporter
	{
		requiredAddons[] =
		{
			"DZ_Data",
			"DZ_Scripts",
			"ZenModCore"
		};
	};
};

class CfgMods
{
	class ZenClientCrashReporter
	{
		author = "Zenarchist";
		type = "mod";
		class defs
		{
			class gameScriptModule
			{
				value = "";
				files[] = 
				{ 
					"ZenClientCrashReporter/scripts/3_Game"
				};
			};
			class worldScriptModule
			{
				value = "";
				files[] = 
				{ 
					"ZenClientCrashReporter/scripts/4_World"
				};
			};
			class missionScriptModule
			{
				value = "";
				files[] = 
				{ 
					"ZenClientCrashReporter/scripts/5_Mission"
				};
			};
		};
	};
};