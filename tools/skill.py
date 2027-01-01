#!/usr/bin/env python3
"""Write src/skill_data.blood, the agent skill that `kaiju --skill` prints: python3 tools/skill.py"""
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
with open(os.path.join(ROOT, 'skills/kaiju/SKILL.md'), encoding='utf-8') as file:
    text = file.read()
text = text.replace('\\', '\\\\').replace('"', '\\"').replace('$', '$$')
with open(os.path.join(ROOT, 'src/skill_data.blood'), 'w', encoding='utf-8') as file:
    file.write(f'''/// The agent skill that `kaiju --skill` prints. `tools/skill.py` writes this file from `skills/kaiju/SKILL.md`.
namespace kaiju

pub const SKILL: str = "{text}"
''')
