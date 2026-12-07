"""The generated hook table must match its sources and keep name resolution safe.

The table is what a mod manifest is resolved against, so it is tested like the
coverage numbers: the committed include has to equal a fresh render, a known
`Class::Method` has to reach the vtable's address, an overload shared by two
addresses must not resolve at all, and a per-function symbol must win a name
clash against a slot label.
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tools/function_names"))

import gen_hook_symbols as gen  # noqa: E402


class HookSymbolsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = dict(gen.merge())

    def test_include_is_current(self):
        text = gen.render(gen.merge())
        committed = gen.OUT.read_text(encoding="utf-8")
        self.assertEqual(
            committed, text,
            "src/recomp_hook_symbols.inc is stale; run scripts/gen_hook_symbols.py")

    def test_vtable_slot_resolves_to_its_address(self):
        # CTextureContext +0x050 is GetName; the slot table points at 0x003FA9B0.
        self.assertEqual(self.rows.get("ctexture_context_get_name"), 0x003FA9B0)

    def test_camel_case_is_normalised_the_runtime_way(self):
        self.assertEqual(gen.normalise("CTextureContext::GetName"),
                         "ctexture_context_get_name")
        self.assertEqual(gen.normalise("ctexture_context_get_name"),
                         "ctexture_context_get_name")
        self.assertEqual(gen.normalise("CXR_Model_BSP2::Phys_IntersectLine"),
                         "cxr_model_bsp2_phys_intersect_line")

    def test_overloaded_name_is_not_in_the_table(self):
        # CTextureContext::MakeDirty fills two slots with different bodies.
        self.assertNotIn("ctexture_context_make_dirty", self.rows)

    def test_a_function_symbol_wins_a_name_clash(self):
        symbols = dict(gen.symbols())
        slots = gen.slot_symbols()
        clash = next(((name, va) for name, va in slots
                      if name in symbols and symbols[name] != va), None)
        self.assertIsNotNone(clash, "expected at least one symbol/slot name clash")
        name, slot_va = clash
        self.assertEqual(self.rows[name], symbols[name])
        self.assertNotEqual(self.rows[name], slot_va)


if __name__ == "__main__":
    unittest.main()
