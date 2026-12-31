import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
EMBED_SCRIPT = REPO_ROOT / "scripts" / "embed_shaders.py"
CHECK_SCRIPT = REPO_ROOT / "scripts" / "check_shaders.py"


class TestShaderTools(unittest.TestCase):
    def _run_embed(self, shaders_dir: Path, out_hpp: Path) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(EMBED_SCRIPT), str(shaders_dir), str(out_hpp)],
            capture_output=True,
            text=True,
        )

    def _run_check(self, shaders_dir: Path) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(CHECK_SCRIPT), str(shaders_dir)],
            capture_output=True,
            text=True,
        )

    def test_embed_shaders_finds_relative_path(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            shaders_dir = tmp_path / "shaders"
            post_dir = shaders_dir / "post"
            post_dir.mkdir(parents=True)
            glsl_text = (
                "#version 300 es\n"
                "precision highp float;\n"
                "out vec4 FragColor;\n"
                "void main() { FragColor = vec4(1.0); }\n"
            )
            (post_dir / "composite.frag").write_text(glsl_text, encoding="utf-8")

            out_hpp = tmp_path / "generated" / "embedded_shaders.hpp"
            res = self._run_embed(shaders_dir, out_hpp)
            self.assertEqual(res.returncode, 0, msg=res.stderr)
            self.assertTrue(out_hpp.is_file())

            generated = out_hpp.read_text(encoding="utf-8")
            self.assertIn("namespace igfx::embedded", generated)
            self.assertIn("const char* Find(const char* rel_path)", generated)
            self.assertIn('"post/composite.frag"', generated)
            self.assertIn(glsl_text, generated)

    def test_embed_shaders_empty_dir(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            shaders_dir = tmp_path / "empty_shaders"
            shaders_dir.mkdir(parents=True)
            out_hpp = tmp_path / "embedded_shaders.hpp"

            res = self._run_embed(shaders_dir, out_hpp)
            self.assertEqual(res.returncode, 0, msg=res.stderr)
            self.assertTrue(out_hpp.is_file())

            generated = out_hpp.read_text(encoding="utf-8")
            self.assertIn("namespace igfx::embedded", generated)
            self.assertIn("const char* Find(const char* rel_path)", generated)
            self.assertIn("nullptr", generated)

    def test_embed_shaders_handles_raw_string_terminator(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            shaders_dir = tmp_path / "shaders"
            shaders_dir.mkdir(parents=True)
            glsl_text = (
                "// Tricky string with )\" and )IGFX\" inside\n"
                "#version 300 es\n"
                "precision highp float;\n"
                "void main() {}\n"
            )
            (shaders_dir / "tricky.frag").write_text(glsl_text, encoding="utf-8")
            out_hpp = tmp_path / "embedded_shaders.hpp"

            res = self._run_embed(shaders_dir, out_hpp)
            self.assertEqual(res.returncode, 0, msg=res.stderr)

            generated = out_hpp.read_text(encoding="utf-8")
            self.assertIn('"tricky.frag"', generated)
            self.assertIn(glsl_text, generated)
            # Ensure the chosen raw string delimiter does not collide with )IGFX"
            self.assertNotIn('R"IGFX(', generated)

    def test_check_shaders_valid_es300(self):
        with tempfile.TemporaryDirectory() as tmp:
            shaders_dir = Path(tmp)
            (shaders_dir / "valid.frag").write_text(
                "#version 300 es\n"
                "precision highp float;\n"
                "in vec2 v_uv;\n"
                "out vec4 FragColor;\n"
                "void main() {\n"
                "    FragColor = vec4(v_uv, 0.0, 1.0);\n"
                "}\n",
                encoding="utf-8",
            )
            res = self._run_check(shaders_dir)
            self.assertEqual(res.returncode, 0, msg=res.stdout + res.stderr)

    def test_check_shaders_rejects_missing_precision(self):
        with tempfile.TemporaryDirectory() as tmp:
            shaders_dir = Path(tmp)
            (shaders_dir / "no_prec.frag").write_text(
                "#version 300 es\n"
                "out vec4 FragColor;\n"
                "void main() { FragColor = vec4(1.0); }\n",
                encoding="utf-8",
            )
            res = self._run_check(shaders_dir)
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("precision", (res.stdout + res.stderr).lower())

    def test_check_shaders_rejects_unbalanced_braces(self):
        with tempfile.TemporaryDirectory() as tmp:
            shaders_dir = Path(tmp)
            (shaders_dir / "unbalanced.frag").write_text(
                "#version 300 es\n"
                "precision mediump float;\n"
                "out vec4 FragColor;\n"
                "void main() {\n"
                "    FragColor = vec4(1.0);\n",
                encoding="utf-8",
            )
            res = self._run_check(shaders_dir)
            self.assertNotEqual(res.returncode, 0)
            combined = (res.stdout + res.stderr).lower()
            self.assertTrue("brace" in combined or "unbalanced" in combined)

    def test_check_shaders_rejects_bad_version(self):
        with tempfile.TemporaryDirectory() as tmp:
            shaders_dir = Path(tmp)
            bad_core = shaders_dir / "desktop.frag"
            bad_core.write_text(
                "#version 460 core\n"
                "precision highp float;\n"
                "void main() {}\n",
                encoding="utf-8",
            )
            res1 = self._run_check(shaders_dir)
            self.assertNotEqual(res1.returncode, 0)
            self.assertIn("version", (res1.stdout + res1.stderr).lower())
            bad_core.unlink()

            not_first = shaders_dir / "late_version.frag"
            not_first.write_text(
                "precision highp float;\n"
                "#version 300 es\n"
                "void main() {}\n",
                encoding="utf-8",
            )
            res2 = self._run_check(shaders_dir)
            self.assertNotEqual(res2.returncode, 0)
            self.assertIn("version", (res2.stdout + res2.stderr).lower())

    def test_check_shaders_ignores_comments_and_snippets(self):
        with tempfile.TemporaryDirectory() as tmp:
            shaders_dir = Path(tmp)
            (shaders_dir / "commented.frag").write_text(
                "#version 300 es\n"
                "precision lowp float;\n"
                "// Unbalanced brace in line comment: { (\n"
                "/* Unbalanced brace in block comment: } ) */\n"
                "void main() {}\n",
                encoding="utf-8",
            )
            (shaders_dir / "helper.glsl").write_text(
                "// @snippet\n"
                "vec3 helperFn(vec3 c) {\n"
                "    return c * 0.5;\n"
                "}\n",
                encoding="utf-8",
            )
            (shaders_dir / "frag_snippet.frag").write_text(
                "// @snippet\n"
                "vec4 fragSnippet() { return vec4(1.0); }\n",
                encoding="utf-8",
            )
            res = self._run_check(shaders_dir)
            self.assertEqual(res.returncode, 0, msg=res.stdout + res.stderr)


if __name__ == "__main__":
    unittest.main()
