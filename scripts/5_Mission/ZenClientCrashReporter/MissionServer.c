modded class MissionServer 
{
	override void InvokeOnConnect(PlayerBase player, PlayerIdentity identity)
	{
		super.InvokeOnConnect(player, identity);
		
		if (!GetZenClientCrashReporterConfig().EnableClientReports)
			return;
		
		if (GetZenClientCrashReporterConfig().ShouldIgnorePlayer(player.GetIdentity().GetId()))
			return;
		
		GetRPCManager().SendRPC(ZEN_RPC, "RPC_ReceiveRequestForClientLogs", new Param3<bool, int, ref array<string>>(true, GetZenClientCrashReporterConfig().MaxDays, GetZenClientCrashReporterConfig().SuppressMatches), true, identity);
	}
}