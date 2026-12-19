using System;
using System.Collections.Generic;
using System.IO;

namespace ForestryRegrowth
{
    // No Unity dependencies: the same resource accounting runs in tests and in the game.
    public sealed class TreeRecord
    {
        public string Prefab;
        public float X, Y, Z;
        public bool Single;
        public long ReadyAt;
        public long RetryAt;
    }

    public sealed class SiteRecord
    {
        public ushort Id;
        public uint BuildIndex;
        public float X, Z;
        public int Credit;
    }

    public enum RestoreResult { Restored, Obstructed, Retry }

    public interface IForestWorld
    {
        // Removing a tree must return its original appearance and location for regrowth.
        bool Remove(uint id, out TreeRecord tree);
        RestoreResult Restore(TreeRecord tree);
    }

    public sealed class ForestState
    {
        public const int MaxRecords = 2097152;
        public readonly Dictionary<ushort, SiteRecord> Sites = new Dictionary<ushort, SiteRecord>();
        public readonly List<TreeRecord> Regrowing = new List<TreeRecord>();
        public long TotalHarvested;
        public long TotalRegrown;
        public bool Suspended;
        private int cursor;

        public SiteRecord GetSite(ushort id, uint buildIndex, float x, float z)
        {
            SiteRecord site;
            if (!Sites.TryGetValue(id, out site) || site.BuildIndex != buildIndex ||
                Math.Abs(site.X - x) > 0.5f || Math.Abs(site.Z - z) > 0.5f)
            {
                site = new SiteRecord { Id = id, BuildIndex = buildIndex, X = x, Z = z };
                Sites[id] = site;
            }
            return site;
        }

        public static int Available(SiteRecord site, int trees, int unitsPerTree)
        {
            // The DLC subsequently evaluates (CountResource + 9) / 10.
            return (int)Math.Min((int.MaxValue - 9) / 10, site.Credit + (long)Math.Max(0, trees) * unitsPerTree);
        }

        public int Harvest(SiteRecord site, IList<uint> candidates, int requested, int unitsPerTree,
                           long now, int regrowthDays, IForestWorld world)
        {
            if (Suspended || requested <= 0) return 0;
            if (unitsPerTree < 100 || unitsPerTree > 100000 || regrowthDays < 1 || regrowthDays > 36500)
                throw new ArgumentOutOfRangeException("Invalid harvest settings");

            // Harvest only the number needed to supply this request. Partial log yields are
            // retained, so tiny extraction ticks cannot consume a whole tree every time.
            long available = site.Credit;
            for (int i = 0; i < candidates.Count && available < requested; ++i)
            {
                if (Regrowing.Count >= MaxRecords) break;
                TreeRecord tree;
                if (!world.Remove(candidates[i], out tree)) continue;
                tree.ReadyAt = AddDays(now, regrowthDays);
                tree.RetryAt = tree.ReadyAt;
                Regrowing.Add(tree);
                available += unitsPerTree;
                ++TotalHarvested;
            }
            int delivered = (int)Math.Min(available, requested);
            site.Credit = (int)(available - delivered);
            return delivered;
        }

        public int Advance(long now, IForestWorld world, int budget, bool restoreImmediately)
        {
            int restored = 0;
            int checks = Math.Min(Math.Max(0, budget), Regrowing.Count);
            for (int i = 0; i < checks && Regrowing.Count != 0; ++i)
            {
                if (cursor >= Regrowing.Count) cursor = 0;
                TreeRecord tree = Regrowing[cursor];
                if (!restoreImmediately && (now < tree.ReadyAt || now < tree.RetryAt)) { ++cursor; continue; }
                RestoreResult result = world.Restore(tree);
                if (result == RestoreResult.Retry)
                {
                    tree.RetryAt = AddDays(now, 1);
                    ++cursor;
                    continue;
                }
                // Development on a cut site cancels regrowth; never plant through a road
                // or building. A full tree buffer or missing asset is retried later.
                int last = Regrowing.Count - 1;
                Regrowing[cursor] = Regrowing[last];
                Regrowing.RemoveAt(last);
                if (result == RestoreResult.Restored) { ++restored; ++TotalRegrown; }
            }
            return restored;
        }

        public static long AddDays(long ticks, int days)
        {
            long amount = TimeSpan.TicksPerDay * (long)days;
            return Math.Min(DateTime.MaxValue.Ticks - amount, Math.Max(0, ticks)) + amount;
        }
    }

    public static class ForestSave
    {
        private const uint Magic = 0x46524731; // FRG1
        private const int Version = 1;

        public static byte[] Write(ForestState state)
        {
            using (MemoryStream stream = new MemoryStream())
            using (BinaryWriter writer = new BinaryWriter(stream))
            {
                writer.Write(Magic);
                writer.Write(Version);
                writer.Write(state.TotalHarvested);
                writer.Write(state.TotalRegrown);
                writer.Write(state.Suspended);
                writer.Write(state.Sites.Count);
                foreach (SiteRecord site in state.Sites.Values)
                {
                    writer.Write(site.Id); writer.Write(site.BuildIndex);
                    writer.Write(site.X); writer.Write(site.Z); writer.Write(site.Credit);
                }
                writer.Write(state.Regrowing.Count);
                foreach (TreeRecord tree in state.Regrowing)
                {
                    writer.Write(tree.Prefab); writer.Write(tree.X); writer.Write(tree.Y); writer.Write(tree.Z);
                    writer.Write(tree.Single); writer.Write(tree.ReadyAt); writer.Write(tree.RetryAt);
                }
                writer.Flush();
                return stream.ToArray();
            }
        }

        public static ForestState Read(byte[] data)
        {
            if (data == null || data.Length == 0) return new ForestState();
            if (data.Length > 256 * 1024 * 1024) throw new InvalidDataException("Regrowth save is too large");
            using (MemoryStream stream = new MemoryStream(data, false))
            using (BinaryReader reader = new BinaryReader(stream))
            {
                if (reader.ReadUInt32() != Magic || reader.ReadInt32() != Version)
                    throw new InvalidDataException("Unsupported Forestry Regrowth save format");
                ForestState state = new ForestState();
                state.TotalHarvested = reader.ReadInt64(); state.TotalRegrown = reader.ReadInt64();
                state.Suspended = reader.ReadBoolean();
                int sites = ReadCount(reader, 65536);
                for (int i = 0; i < sites; ++i)
                {
                    SiteRecord site = new SiteRecord();
                    site.Id = reader.ReadUInt16(); site.BuildIndex = reader.ReadUInt32();
                    site.X = Coordinate(reader); site.Z = Coordinate(reader); site.Credit = reader.ReadInt32();
                    if (site.Credit < 0 || site.Credit > 100000 || state.Sites.ContainsKey(site.Id))
                        throw new InvalidDataException("Invalid forestry site");
                    state.Sites.Add(site.Id, site);
                }
                int count = ReadCount(reader, ForestState.MaxRecords);
                for (int i = 0; i < count; ++i)
                {
                    TreeRecord tree = new TreeRecord();
                    tree.Prefab = reader.ReadString();
                    if (tree.Prefab.Length == 0 || tree.Prefab.Length > 2048)
                        throw new InvalidDataException("Invalid tree asset name");
                    tree.X = Coordinate(reader); tree.Y = Coordinate(reader); tree.Z = Coordinate(reader);
                    tree.Single = reader.ReadBoolean(); tree.ReadyAt = reader.ReadInt64(); tree.RetryAt = reader.ReadInt64();
                    if (tree.ReadyAt < 0 || tree.ReadyAt > DateTime.MaxValue.Ticks ||
                        tree.RetryAt < 0 || tree.RetryAt > DateTime.MaxValue.Ticks)
                        throw new InvalidDataException("Invalid regrowth time");
                    state.Regrowing.Add(tree);
                }
                if (stream.Position != stream.Length) throw new InvalidDataException("Unexpected trailing save data");
                return state;
            }
        }

        private static int ReadCount(BinaryReader reader, int max)
        {
            int value = reader.ReadInt32();
            if (value < 0 || value > max) throw new InvalidDataException("Invalid record count");
            return value;
        }

        private static float Coordinate(BinaryReader reader)
        {
            float value = reader.ReadSingle();
            if (float.IsNaN(value) || float.IsInfinity(value) || Math.Abs(value) > 100000)
                throw new InvalidDataException("Invalid tree coordinate");
            return value;
        }
    }
}
