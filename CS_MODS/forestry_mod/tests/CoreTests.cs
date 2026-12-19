using System;
using System.Collections.Generic;
using System.IO;
using ForestryRegrowth;

sealed class FakeWorld : IForestWorld
{
    public readonly HashSet<uint> Trees = new HashSet<uint>();
    public int Restored;
    public RestoreResult Result = RestoreResult.Restored;
    public FakeWorld(params uint[] ids) { foreach (uint id in ids) Trees.Add(id); }
    public bool Remove(uint id, out TreeRecord tree)
    {
        tree = null;
        if (!Trees.Remove(id)) return false;
        tree = new TreeRecord { Prefab = "Oak", X = id, Y = 60, Z = 20, Single = true };
        return true;
    }
    public RestoreResult Restore(TreeRecord tree)
    {
        if (Result == RestoreResult.Restored) { ++Restored; Trees.Add((uint)tree.X); }
        return Result;
    }
}

static class CoreTests
{
    static int passed;
    static long now = new DateTime(2026, 1, 1).Ticks;
    static void Equal<T>(T expected, T actual, string message)
    {
        if (!EqualityComparer<T>.Default.Equals(expected, actual))
            throw new Exception(message + ": expected " + expected + ", got " + actual);
    }
    static void Test(string name, Action test) { test(); ++passed; Console.WriteLine("PASS " + name); }
    static SiteRecord Site(ForestState s, ushort id = 1) { return s.GetSite(id, 100, 0, 0); }
    static int Harvest(ForestState s, FakeWorld w, SiteRecord site, int requested, params uint[] ids)
    { return s.Harvest(site, ids, requested, 1000, now, 180, w); }

    static void Main()
    {
        Test("wood production is capped by real trees", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1, 2); var site = Site(s);
            Equal(2000, Harvest(s, w, site, 3500, 1, 2), "finite stock");
            Equal(0, w.Trees.Count, "trees disappear");
            Equal(2, s.Regrowing.Count, "both trees scheduled");
            Equal(0, Harvest(s, w, site, 1000, 1, 2), "no repeated harvest of stale IDs");
        });
        Test("small extraction ticks preserve partial tree yield", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1, 2); var site = Site(s);
            for (int i = 0; i < 10; ++i) Equal(100, Harvest(s, w, site, 100, 1, 2), "small delivery");
            Equal(1L, s.TotalHarvested, "exactly one tree consumed");
            Equal(0, site.Credit, "exact accounting");
            Equal(1, w.Trees.Count, "unused mature tree retained");
        });
        Test("full input buffer does not harvest any trees", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1); var site = Site(s);
            Equal(0, Harvest(s, w, site, 0, 1), "no demand");
            Equal(1, w.Trees.Count, "tree untouched");
        });
        Test("two plantations cannot double spend the same tree", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1); var a = Site(s, 1); var b = Site(s, 2);
            Equal(1000, Harvest(s, w, a, 1000, 1), "first harvest");
            Equal(0, Harvest(s, w, b, 1000, 1), "second plantation exhausted");
        });
        Test("regrowth waits for exact game-time deadline", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1); Harvest(s, w, Site(s), 1000, 1);
            long deadline = ForestState.AddDays(now, 180);
            Equal(0, s.Advance(deadline - 1, w, 10, false), "not a tick early");
            Equal(1, s.Advance(deadline, w, 10, false), "returns on deadline");
            Equal(0, s.Regrowing.Count, "regrowth record removed");
            Equal(1000, Harvest(s, w, Site(s), 1000, 1), "newly mature tree usable");
        });
        Test("paused or backward clock cannot accelerate regrowth", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1); Harvest(s, w, Site(s), 1000, 1);
            for (int i = 0; i < 100; ++i) s.Advance(now - 100, w, 10, false);
            Equal(0, w.Restored, "no wall-clock regrowth");
        });
        Test("save and load preserve deadlines and remaining wood", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(4); Harvest(s, w, Site(s), 250, 4);
            s = ForestSave.Read(ForestSave.Write(s));
            Equal(750, s.Sites[1].Credit, "remaining wood survives reload");
            Equal(ForestState.AddDays(now, 180), s.Regrowing[0].ReadyAt, "timer survives reload");
            Equal("Oak", s.Regrowing[0].Prefab, "original asset saved");
            Equal(750, Harvest(s, w, Site(s), 1000, 4), "reload grants no new tree");
            Equal(1, s.Advance(ForestState.AddDays(now, 180), w, 10, false), "restores after reload");
        });
        Test("new building reusing an ID cannot inherit old wood", delegate
        {
            var s = new ForestState(); Site(s).Credit = 900;
            Equal(0, s.GetSite(1, 101, 0, 0).Credit, "build index invalidation");
            s.Sites[1].Credit = 900;
            Equal(0, s.GetSite(1, 101, 50, 0).Credit, "relocation invalidation");
        });
        Test("roads and buildings cancel regrowth at occupied spots", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1); Harvest(s, w, Site(s), 1000, 1);
            w.Result = RestoreResult.Obstructed;
            Equal(0, s.Advance(ForestState.AddDays(now, 180), w, 10, false), "no overlapping tree");
            Equal(0, s.Regrowing.Count, "cancelled record removed");
        });
        Test("full tree buffer or missing asset retries without losing tree", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1); Harvest(s, w, Site(s), 1000, 1);
            long deadline = ForestState.AddDays(now, 180);
            w.Result = RestoreResult.Retry; s.Advance(deadline, w, 10, false);
            Equal(1, s.Regrowing.Count, "pending tree retained");
            w.Result = RestoreResult.Restored;
            Equal(0, s.Advance(deadline, w, 10, false), "retry is throttled");
            Equal(1, s.Advance(ForestState.AddDays(deadline, 1), w, 10, false), "later retry succeeds");
        });
        Test("restore command works while harvesting is suspended", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1, 2); var site = Site(s);
            Harvest(s, w, site, 1000, 1); s.Suspended = true;
            Equal(0, Harvest(s, w, site, 1000, 2), "suspended extraction");
            Equal(1, s.Advance(now, w, 10, true), "manual restoration skips timer");
            Equal(true, ForestSave.Read(ForestSave.Write(s)).Suspended, "suspension saved per city");
        });
        Test("regrowth work is bounded and all records eventually visited", delegate
        {
            var s = new ForestState(); var w = new FakeWorld();
            for (uint i = 1; i <= 1000; ++i) w.Trees.Add(i);
            var ids = new List<uint>(w.Trees);
            s.Harvest(Site(s), ids, 1000000, 1000, now, 180, w);
            long due = ForestState.AddDays(now, 180);
            Equal(128, s.Advance(due, w, 128, false), "per-frame budget");
            while (s.Regrowing.Count > 0) s.Advance(due, w, 128, false);
            Equal(1000, w.Restored, "no skipped records");
        });
        Test("expanded forests cannot overflow the game's resource scaling", delegate
        {
            int available = ForestState.Available(Site(new ForestState()), 2000000, 100000);
            Equal(true, available * 10 + 9 > 0, "stock scaling stays positive");
        });
        Test("corrupt save is rejected rather than silently resetting forest", delegate
        {
            var s = new ForestState(); var w = new FakeWorld(1); Harvest(s, w, Site(s), 1000, 1);
            byte[] bytes = ForestSave.Write(s); Array.Resize(ref bytes, bytes.Length - 3);
            bool rejected = false;
            try { ForestSave.Read(bytes); } catch (EndOfStreamException) { rejected = true; }
            Equal(true, rejected, "truncated file rejected");
            bytes = ForestSave.Write(s); bytes[0] = 0;
            rejected = false;
            try { ForestSave.Read(bytes); } catch (InvalidDataException) { rejected = true; }
            Equal(true, rejected, "bad version/magic rejected");
        });
        Console.WriteLine("All " + passed + " behavioral tests passed.");
    }
}
