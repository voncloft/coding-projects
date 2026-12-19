using System;
using System.IO;
using System.Xml.Serialization;
using CitiesHarmony.API;
using ColossalFramework;
using ColossalFramework.IO;
using ColossalFramework.UI;
using ICities;
using UnityEngine;

[assembly: System.Reflection.AssemblyTitle("Forestry Regrowth")]
[assembly: System.Reflection.AssemblyVersion("0.1.0.0")]

namespace ForestryRegrowth
{
    public class Settings
    {
        public int RegrowthDays = 180;
        public int UnitsPerTree = 1000;
        public bool IncludeZoned = true;
        public bool RestrictToArea = true;
        public static Settings Current = new Settings();
        private static string FileName { get { return Path.Combine(DataLocation.localApplicationData, "ForestryRegrowth.xml"); } }

        public static void Load()
        {
            try
            {
                if (File.Exists(FileName))
                    using (FileStream stream = File.OpenRead(FileName))
                        Current = (Settings)new XmlSerializer(typeof(Settings)).Deserialize(stream);
                Current.RegrowthDays = Math.Max(1, Math.Min(36500, Current.RegrowthDays));
                Current.UnitsPerTree = Math.Max(100, Math.Min(100000, Current.UnitsPerTree));
            }
            catch (Exception e) { Current = new Settings(); Mod.Log("Using default settings: " + e.Message); }
        }

        public static void Save()
        {
            try
            {
                string temporary = FileName + ".new";
                using (FileStream stream = File.Create(temporary)) new XmlSerializer(typeof(Settings)).Serialize(stream, Current);
                if (File.Exists(FileName)) File.Delete(FileName);
                File.Move(temporary, FileName);
            }
            catch (Exception e) { Mod.Log("Could not save options: " + e); }
        }
    }

    public class Mod : IUserMod
    {
        public string Name { get { return "Forestry Regrowth"; } }
        public string Description { get { return "Forestry consumes real map trees. Exhausted forests recover after a configurable wait."; } }
        public static void Log(string text) { Debug.Log("[Forestry Regrowth] " + text); }

        public void OnEnabled()
        {
            Settings.Load();
            HarmonyHelper.DoOnHarmonyReady(delegate { Patches.Install(); });
        }

        public void OnDisabled()
        {
            ForestRuntime.Loaded = false;
            if (HarmonyHelper.IsHarmonyInstalled) Patches.Uninstall();
        }

        public void OnSettingsUI(UIHelperBase helper)
        {
            Settings.Load();
            UIHelperBase group = helper.AddGroup("Forestry Regrowth");
            int[] days = { 7, 30, 90, 180, 365, 1825, 3650 };
            string[] dayNames = { "7 game days", "30 game days", "90 game days", "180 game days", "1 game year", "5 game years", "10 game years" };
            int dayChoice = Array.IndexOf(days, Settings.Current.RegrowthDays);
            group.AddDropdown("Time for harvested trees to return", dayNames, dayChoice < 0 ? 3 : dayChoice,
                delegate(int i) { Settings.Current.RegrowthDays = days[i]; Settings.Save(); });
            int[] yields = { 250, 500, 1000, 2000, 4000 };
            string[] yieldNames = { "250 units", "500 units", "1,000 units", "2,000 units", "4,000 units" };
            int yieldChoice = Array.IndexOf(yields, Settings.Current.UnitsPerTree);
            group.AddDropdown("Raw wood from each mature tree", yieldNames, yieldChoice < 0 ? 2 : yieldChoice,
                delegate(int i) { Settings.Current.UnitsPerTree = yields[i]; Settings.Save(); });
            group.AddCheckbox("Apply to yellow-zoned forestry extractors too", Settings.Current.IncludeZoned,
                delegate(bool value) { Settings.Current.IncludeZoned = value; Settings.Save(); });
            group.AddCheckbox("Only harvest within the same district or industry area", Settings.Current.RestrictToArea,
                delegate(bool value) { Settings.Current.RestrictToArea = value; Settings.Save(); });
            group.AddSpace(12);
            group.AddButton("Show forest status", delegate
            {
                string status;
                lock (ForestRuntime.Gate)
                {
                    status = !ForestRuntime.Loaded ? "Load a city to view its forestry status." :
                        "Trees harvested: " + ForestRuntime.State.TotalHarvested + "\nTrees regrown: " + ForestRuntime.State.TotalRegrown +
                        "\nTrees waiting to regrow: " + ForestRuntime.State.Regrowing.Count +
                        "\nHarvesting: " + (ForestRuntime.Active ? "active" : "suspended") +
                        (ForestRuntime.Restoring ? "\nRestoration in progress. Let the simulation run." : "");
                    if (ForestRuntime.LastError.Length != 0) status += "\n\n" + ForestRuntime.LastError;
                }
                UIView.library.ShowModal<ExceptionPanel>("ExceptionPanel").SetMessage("Forestry Regrowth", status, false);
            });
            group.AddButton("Restore harvested trees and suspend this mod in this city", delegate
            {
                if (!ForestRuntime.Loaded) { Log("Load a city before restoring its trees."); return; }
                Singleton<SimulationManager>.instance.AddAction(delegate
                {
                    lock (ForestRuntime.Gate)
                    {
                        ForestRuntime.State.Suspended = true;
                        ForestRuntime.Restoring = true;
                        Mod.Log("Restoring harvested trees. Let the simulation run, then save before disabling the mod.");
                    }
                });
            });
            group.AddButton("Resume harvesting in this city", delegate
            {
                lock (ForestRuntime.Gate) { ForestRuntime.State.Suspended = false; ForestRuntime.Restoring = false; }
            });
        }
    }

    public class Loading : LoadingExtensionBase
    {
        public override void OnLevelLoaded(LoadMode mode)
        {
            ForestRuntime.Loaded = mode == LoadMode.NewGame || mode == LoadMode.LoadGame || mode == LoadMode.NewGameFromScenario;
            if (HarmonyHelper.IsHarmonyInstalled) Patches.Install();
            if (ForestRuntime.Loaded)
                Mod.Log("City loaded: " + ForestRuntime.State.Regrowing.Count + " trees waiting for regrowth. " +
                        (ForestRuntime.HooksReady ? "Hooks ready." : "Harmony or extraction hooks unavailable."));
        }
        public override void OnLevelUnloading() { ForestRuntime.Reset(); }
    }

    public class Simulation : ThreadingExtensionBase
    {
        public override void OnBeforeSimulationFrame()
        {
            try { ForestRuntime.Tick(); }
            catch (Exception e)
            {
                ForestRuntime.Loaded = false;
                ForestRuntime.LastError = "Regrowth stopped after an error; pending trees remain in the save.";
                Mod.Log(ForestRuntime.LastError + " " + e);
            }
        }
    }

    public class SaveData : SerializableDataExtensionBase
    {
        public const string Key = "von.ForestryRegrowth.v1";
        private byte[] unreadableData;
        public override void OnCreated(ISerializableData data)
        {
            base.OnCreated(data);
            ForestRuntime.Reset(); unreadableData = null;
        }
        public override void OnLoadData()
        {
            byte[] data = serializableDataManager.LoadData(Key);
            lock (ForestRuntime.Gate)
            {
                try { ForestRuntime.State = ForestSave.Read(data); }
                catch (Exception e)
                {
                    unreadableData = data;
                    ForestRuntime.LoadFailed = true;
                    ForestRuntime.LastError = "Saved regrowth data could not be read. Harvesting is disabled; original data will be preserved.";
                    Mod.Log(ForestRuntime.LastError + " " + e);
                }
            }
        }
        public override void OnSaveData()
        {
            lock (ForestRuntime.Gate)
                serializableDataManager.SaveData(Key, unreadableData ?? ForestSave.Write(ForestRuntime.State));
        }
    }
}
