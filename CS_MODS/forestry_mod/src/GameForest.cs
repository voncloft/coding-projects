using System;
using System.Collections.Generic;
using ColossalFramework;
using UnityEngine;

namespace ForestryRegrowth
{
    public sealed class GameForestWorld : IForestWorld
    {
        private const TreeInstance.Flags Excluded = TreeInstance.Flags.Deleted | TreeInstance.Flags.Hidden |
            TreeInstance.Flags.FixedHeight | TreeInstance.Flags.Burning | TreeInstance.Flags.FireDamage;

        public static bool Harvestable(ref TreeInstance tree)
        {
            TreeInfo info = tree.Info;
            return (tree.m_flags & (ushort)TreeInstance.Flags.Created) != 0 &&
                (tree.m_flags & (ushort)Excluded) == 0 && tree.GrowState != 0 && info != null &&
                info.m_generatedInfo != null && info.m_generatedInfo.m_size.y >= 2f;
        }

        public void Collect(Vector3 center, float radius, byte park, byte district, List<uint> results)
        {
            results.Clear();
            TreeManager tm = Singleton<TreeManager>.instance;
            DistrictManager dm = Singleton<DistrictManager>.instance;
            radius = Mathf.Clamp(radius, 1f, 512f);
            int resolution = TreeManager.TREEGRID_RESOLUTION;
            float half = resolution * 0.5f;
            int minX = Mathf.Clamp((int)((center.x - radius) / TreeManager.TREEGRID_CELL_SIZE + half), 0, resolution - 1);
            int maxX = Mathf.Clamp((int)((center.x + radius) / TreeManager.TREEGRID_CELL_SIZE + half), 0, resolution - 1);
            int minZ = Mathf.Clamp((int)((center.z - radius) / TreeManager.TREEGRID_CELL_SIZE + half), 0, resolution - 1);
            int maxZ = Mathf.Clamp((int)((center.z + radius) / TreeManager.TREEGRID_CELL_SIZE + half), 0, resolution - 1);
            float squaredRadius = radius * radius;
            for (int z = minZ; z <= maxZ; ++z)
            for (int x = minX; x <= maxX; ++x)
            {
                uint id = tm.m_treeGrid[z * resolution + x];
                int guard = 0;
                while (id != 0 && id < tm.m_trees.m_buffer.Length && ++guard <= tm.m_trees.m_buffer.Length)
                {
                    ref TreeInstance tree = ref tm.m_trees.m_buffer[id];
                    Vector3 p = tree.Position;
                    float dx = p.x - center.x, dz = p.z - center.z;
                    if (dx * dx + dz * dz <= squaredRadius && Harvestable(ref tree) &&
                        (!Settings.Current.RestrictToArea || (park != 0 ? dm.GetPark(p) == park : dm.GetDistrict(p) == district)))
                        results.Add(id);
                    id = tree.m_nextGridTree;
                }
            }
            // Clear from the extractor outward, creating visible gaps rather than random
            // removals scattered across the map. IDs break distance ties deterministically.
            results.Sort(delegate(uint a, uint b)
            {
                Vector3 pa = tm.m_trees.m_buffer[a].Position;
                Vector3 pb = tm.m_trees.m_buffer[b].Position;
                float da = (pa.x - center.x) * (pa.x - center.x) + (pa.z - center.z) * (pa.z - center.z);
                float db = (pb.x - center.x) * (pb.x - center.x) + (pb.z - center.z) * (pb.z - center.z);
                int order = da.CompareTo(db);
                return order != 0 ? order : a.CompareTo(b);
            });
        }

        public bool Remove(uint id, out TreeRecord record)
        {
            record = null;
            TreeManager tm = Singleton<TreeManager>.instance;
            if (id == 0 || id >= tm.m_trees.m_buffer.Length || !Harvestable(ref tm.m_trees.m_buffer[id])) return false;
            TreeInstance tree = tm.m_trees.m_buffer[id];
            Vector3 p = tree.Position;
            record = new TreeRecord { Prefab = tree.Info.name, X = p.x, Y = p.y, Z = p.z, Single = tree.Single };
            tm.ReleaseTree(id);
            // ReleaseTree schedules the normal renderer and natural-resource updates.
            return true;
        }

        public RestoreResult Restore(TreeRecord tree)
        {
            TreeInfo info = PrefabCollection<TreeInfo>.FindLoaded(tree.Prefab);
            if (info == null || info.m_generatedInfo == null) return RestoreResult.Retry;
            TreeManager tm = Singleton<TreeManager>.instance;
            TerrainManager terrain = Singleton<TerrainManager>.instance;
            Vector3 p = new Vector3(tree.X, tree.Y, tree.Z);
            p.y = terrain.SampleDetailHeight(p);
            if (terrain.WaterLevel(new Vector2(p.x, p.z)) > p.y + 0.5f) return RestoreResult.Retry;

            // A player may have replanted manually while this tree was growing.
            int x = Mathf.Clamp((int)(p.x / TreeManager.TREEGRID_CELL_SIZE + TreeManager.TREEGRID_RESOLUTION * 0.5f), 0, TreeManager.TREEGRID_RESOLUTION - 1);
            int z = Mathf.Clamp((int)(p.z / TreeManager.TREEGRID_CELL_SIZE + TreeManager.TREEGRID_RESOLUTION * 0.5f), 0, TreeManager.TREEGRID_RESOLUTION - 1);
            uint other = tm.m_treeGrid[z * TreeManager.TREEGRID_RESOLUTION + x];
            int guard = 0;
            while (other != 0 && other < tm.m_trees.m_buffer.Length && ++guard <= tm.m_trees.m_buffer.Length)
            {
                TreeInstance existing = tm.m_trees.m_buffer[other];
                Vector3 q = existing.Position;
                if ((existing.m_flags & 3) == 1 && Math.Abs(q.x - p.x) < 0.3f && Math.Abs(q.z - p.z) < 0.3f)
                    return RestoreResult.Obstructed;
                other = existing.m_nextGridTree;
            }

            uint id;
            if (!tm.CreateTree(out id, ref Singleton<SimulationManager>.instance.m_randomizer, info, p, tree.Single))
                return RestoreResult.Retry;
            tm.m_trees.m_buffer[id].CalculateTree(id);
            if (tm.m_trees.m_buffer[id].GrowState == 0)
            {
                // Native overlap checks include roads and buildings constructed since logging.
                tm.ReleaseTree(id);
                return RestoreResult.Obstructed;
            }
            tm.UpdateTree(id);
            return RestoreResult.Restored;
        }
    }

    public static class ForestRuntime
    {
        public static readonly object Gate = new object();
        public static ForestState State = new ForestState();
        public static readonly GameForestWorld World = new GameForestWorld();
        private static readonly Dictionary<ushort, List<uint>> Scans = new Dictionary<ushort, List<uint>>();
        private static readonly HashSet<ushort> Drought = new HashSet<ushort>();
        public static bool Loaded;
        public static bool HooksReady;
        public static bool LoadFailed;
        public static bool Restoring;
        public static string LastError = "";
        public static bool Active { get { return Loaded && HooksReady && !LoadFailed && !State.Suspended; } }
        public static long Now { get { return Singleton<SimulationManager>.instance.m_currentGameTime.Ticks; } }

        public static void Reset()
        {
            lock (Gate)
            {
                Loaded = false; Restoring = false; LoadFailed = false; LastError = "";
                State = new ForestState(); Scans.Clear(); Drought.Clear();
            }
        }

        private static SiteRecord Prepare(ushort buildingId, Vector3 center, float radius, out List<uint> candidates)
        {
            Building building = Singleton<BuildingManager>.instance.m_buildings.m_buffer[buildingId];
            SiteRecord site = State.GetSite(buildingId, building.m_buildIndex, building.m_position.x, building.m_position.z);
            if (!Scans.TryGetValue(buildingId, out candidates))
            {
                candidates = new List<uint>(); Scans.Add(buildingId, candidates);
            }
            DistrictManager dm = Singleton<DistrictManager>.instance;
            byte park = dm.GetPark(building.m_position);
            if (park != 0 && !dm.m_parks.m_buffer[park].IsIndustry) park = 0;
            World.Collect(center, radius, park, dm.GetDistrict(building.m_position), candidates);
            return site;
        }

        // Transpiled into the DLC extractor's stock query, not the global resource query.
        public static int CountForDlc(NaturalResourceManager manager, NaturalResourceManager.Resource resource,
                                      Vector3 center, float radius, ushort buildingId)
        {
            if (!Active || resource != NaturalResourceManager.Resource.Forest)
                return manager.CountResource(resource, center, radius);
            lock (Gate)
            {
                List<uint> trees;
                SiteRecord site = Prepare(buildingId, center, radius, out trees);
                return ForestState.Available(site, trees.Count, Settings.Current.UnitsPerTree) * 10;
            }
        }

        // This replaces the input-buffer clamp immediately after CountResource. Its result
        // is the actual newly extracted stock used by vanilla production and buffer logic.
        public static int SupplyDlc(int zero, int requested, ExtractingFacilityAI ai, ushort buildingId)
        {
            if (!Active || ai.m_outputResource != TransferManager.TransferReason.Logs) return Math.Max(zero, requested);
            lock (Gate)
            {
                List<uint> trees; SiteRecord site;
                if (!Scans.TryGetValue(buildingId, out trees) || !State.Sites.TryGetValue(buildingId, out site)) return 0;
                return State.Harvest(site, trees, Math.Max(zero, requested), Settings.Current.UnitsPerTree,
                                     Now, Settings.Current.RegrowthDays, World);
            }
        }

        public static int RecordDlcExtraction(NaturalResourceManager manager, NaturalResourceManager.Resource resource,
                                             int rate, int max, Vector3 center, float radius)
        {
            if (!Active || resource != NaturalResourceManager.Resource.Forest)
                return manager.TryFetchResource(resource, rate, max, center, radius);
            int amount = Math.Max(0, Math.Min(rate, max));
            RecordStatistics(manager, amount);
            return amount;
        }

        public static int SupplyZoned(NaturalResourceManager manager, NaturalResourceManager.Resource resource,
                                      int rate, int max, Vector3 center, float radius, ushort buildingId)
        {
            if (!Active || !Settings.Current.IncludeZoned || resource != NaturalResourceManager.Resource.Forest)
                return manager.TryFetchResource(resource, rate, max, center, radius);
            lock (Gate)
            {
                List<uint> trees;
                SiteRecord site = Prepare(buildingId, center, radius, out trees);
                int requested = (int)Math.Min(int.MaxValue / 100, Math.Max(0, Math.Min(rate, max))) * 100;
                int delivered = State.Harvest(site, trees, requested, Settings.Current.UnitsPerTree,
                                             Now, Settings.Current.RegrowthDays, World);
                // Zoned extractors exchange in 100-unit steps. Keep any remainder instead
                // of losing wood or giving a fractional unit away on save/load.
                site.Credit += delivered % 100;
                int result = delivered / 100;
                if (result == 0) Drought.Add(buildingId); else Drought.Remove(buildingId);
                RecordStatistics(manager, result);
                return result;
            }
        }

        private static void RecordStatistics(NaturalResourceManager manager, int amount)
        {
            manager.m_usedResources.m_tempForest += (uint)amount;
            Singleton<StatisticsManager>.instance.Acquire<StatisticArray>(StatisticType.NaturalResourcesExtracted)
                .Acquire<StatisticInt32>(3, 4).Add(amount);
        }

        public static void KeepZonedExtractor(IndustrialExtractorAI __instance, ushort buildingID, ref Building buildingData)
        {
            if (!Active || !Settings.Current.IncludeZoned || __instance.m_info.m_class.m_subService != ItemClass.SubService.IndustrialForestry) return;
            lock (Gate)
            {
                if (Drought.Contains(buildingID))
                {
                    buildingData.m_flags &= ~Building.Flags.Downgrading;
                    buildingData.m_problems = Notification.AddProblems(buildingData.m_problems, Notification.Problem1.NoNaturalResources);
                }
                else if (Scans.ContainsKey(buildingID))
                    buildingData.m_problems = Notification.RemoveProblems(buildingData.m_problems, Notification.Problem1.NoNaturalResources);
            }
        }

        public static void Tick()
        {
            if (!Loaded || LoadFailed) return;
            lock (Gate)
            {
                State.Advance(Now, World, Restoring ? 1024 : 128, Restoring);
                if (Restoring && State.Regrowing.Count == 0) { Restoring = false; Mod.Log("All harvested trees restored. Harvesting remains suspended."); }
            }
        }
    }
}
