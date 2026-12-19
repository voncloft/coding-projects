using System;
using System.Collections.Generic;
using System.Reflection;
using System.Reflection.Emit;
using HarmonyLib;
using UnityEngine;

namespace ForestryRegrowth
{
    public static class Patches
    {
        public const string Owner = "von.forestryregrowth";
        private static readonly MethodInfo Count = AccessTools.Method(typeof(NaturalResourceManager), "CountResource",
            new Type[] { typeof(NaturalResourceManager.Resource), typeof(Vector3), typeof(float) });
        private static readonly MethodInfo Fetch = AccessTools.Method(typeof(NaturalResourceManager), "TryFetchResource",
            new Type[] { typeof(NaturalResourceManager.Resource), typeof(int), typeof(int), typeof(Vector3), typeof(float) });
        private static readonly MethodInfo Max = AccessTools.Method(typeof(Mathf), "Max", new Type[] { typeof(int), typeof(int) });
        private static readonly MethodInfo Min = AccessTools.Method(typeof(Mathf), "Min", new Type[] { typeof(int), typeof(int) });

        public static void Install()
        {
            if (ForestRuntime.HooksReady) return;
            Harmony harmony = new Harmony(Owner);
            try
            {
                harmony.Patch(AccessTools.Method(typeof(ExtractingFacilityAI), "ProduceGoods"),
                    transpiler: new HarmonyMethod(typeof(Patches), "DlcTranspiler"));
                harmony.Patch(AccessTools.Method(typeof(IndustrialExtractorAI), "SimulationStepActive"),
                    postfix: new HarmonyMethod(typeof(ForestRuntime), "KeepZonedExtractor"),
                    transpiler: new HarmonyMethod(typeof(Patches), "ZonedTranspiler"));
                ForestRuntime.HooksReady = true;
                Mod.Log("Installed DLC and zoned forestry extraction patches.");
            }
            catch (Exception e)
            {
                harmony.UnpatchAll(Owner);
                ForestRuntime.HooksReady = false;
                ForestRuntime.LastError = "Extraction hooks could not be installed. See the game log.";
                Mod.Log("PATCH FAILED; no partial patch remains: " + e);
            }
        }

        public static void Uninstall()
        {
            new Harmony(Owner).UnpatchAll(Owner);
            ForestRuntime.HooksReady = false;
        }

        public static IEnumerable<CodeInstruction> DlcTranspiler(IEnumerable<CodeInstruction> source)
        {
            List<CodeInstruction> code = new List<CodeInstruction>(source);
            int countIndex = -1, supplyIndex = -1, fetchIndex = -1, counts = 0, fetches = 0;
            for (int i = 0; i < code.Count; ++i)
            {
                if (code[i].Calls(Count)) { countIndex = i; ++counts; }
                if (code[i].Calls(Fetch)) { fetchIndex = i; ++fetches; }
            }
            // Fail explicitly on changed game/mod IL instead of silently removing trees
            // without linking those trees to the actual extracted-material buffer.
            if (counts != 1 || fetches != 1 || fetchIndex <= countIndex)
                throw new InvalidOperationException("Unsupported DLC extraction method layout");
            int clamps = 0;
            for (int i = countIndex + 1; i < fetchIndex; ++i)
                if (code[i].Calls(Max) && i > 0 && code[i - 1].Calls(Min)) { supplyIndex = i; ++clamps; }
            if (clamps != 1) throw new InvalidOperationException("DLC input-buffer clamp not found exactly once");

            for (int i = 0; i < code.Count; ++i)
            {
                if (i == countIndex)
                {
                    CodeInstruction arg = new CodeInstruction(OpCodes.Ldarg_1);
                    TransferLabels(code[i], arg);
                    yield return arg;
                    yield return new CodeInstruction(OpCodes.Call, AccessTools.Method(typeof(ForestRuntime), "CountForDlc"));
                }
                else if (i == supplyIndex)
                {
                    CodeInstruction arg = new CodeInstruction(OpCodes.Ldarg_0);
                    TransferLabels(code[i], arg);
                    yield return arg;
                    yield return new CodeInstruction(OpCodes.Ldarg_1);
                    yield return new CodeInstruction(OpCodes.Call, AccessTools.Method(typeof(ForestRuntime), "SupplyDlc"));
                }
                else if (i == fetchIndex)
                {
                    CodeInstruction replacement = new CodeInstruction(OpCodes.Call, AccessTools.Method(typeof(ForestRuntime), "RecordDlcExtraction"));
                    TransferLabels(code[i], replacement);
                    yield return replacement;
                }
                else yield return code[i];
            }
        }

        public static IEnumerable<CodeInstruction> ZonedTranspiler(IEnumerable<CodeInstruction> source)
        {
            List<CodeInstruction> code = new List<CodeInstruction>(source);
            int matches = 0;
            foreach (CodeInstruction item in code) if (item.Calls(Fetch)) ++matches;
            if (matches != 1) throw new InvalidOperationException("Unsupported zoned extraction method layout");
            foreach (CodeInstruction item in code)
            {
                if (!item.Calls(Fetch)) { yield return item; continue; }
                CodeInstruction arg = new CodeInstruction(OpCodes.Ldarg_1);
                TransferLabels(item, arg);
                yield return arg;
                yield return new CodeInstruction(OpCodes.Call, AccessTools.Method(typeof(ForestRuntime), "SupplyZoned"));
            }
        }

        private static void TransferLabels(CodeInstruction from, CodeInstruction to)
        {
            to.labels.AddRange(from.labels);
            to.blocks.AddRange(from.blocks);
        }
    }
}
