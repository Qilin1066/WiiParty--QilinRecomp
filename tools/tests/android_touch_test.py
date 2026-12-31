#!/usr/bin/env python3
"""Run the actual Android overlay's pointer model, and the launcher's messages, on a desktop JVM."""
import argparse
from pathlib import Path
import subprocess
import tempfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--javac', default='javac')
p.add_argument('--java', default='java')
a=p.parse_args()
root=Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([a.javac,'-encoding','UTF-8','-d',tmp,
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/TouchLayout.java'),
                    str(root/'tools/tests/android/TouchLayoutTest.java')],check=True)
    subprocess.run([a.java,'-cp',tmp,'io.github.qilin1066.wiiparty.TouchLayoutTest'],check=True)
    # Another window that keeps the focus while the game is played.
    subprocess.run([a.javac,'-encoding','UTF-8','-d',tmp,
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/PhoneRules.java'),
                    str(root/'tools/tests/android/PhoneRulesTest.java')],check=True)
    subprocess.run([a.java,'-cp',tmp,'io.github.qilin1066.wiiparty.PhoneRulesTest'],check=True)
    # The saves zip: exported, imported over other saves, and foreign or unsafe zips refused (SaveArchive.java).
    subprocess.run([a.javac,'-encoding','UTF-8','-d',tmp,
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/SaveArchive.java'),
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/WholeZip.java'),
                    str(root/'tools/tests/android/SaveArchiveTest.java')],check=True)
    subprocess.run([a.java,'-cp',tmp,'io.github.qilin1066.wiiparty.SaveArchiveTest'],check=True)
    # The launcher's words for a failed build, copy or disc check (plain Java, no Android).
    subprocess.run([a.javac,'-encoding','UTF-8','-d',tmp,
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/Messages.java'),
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/LostSource.java'),
                    str(root/'tools/tests/android/MessagesTest.java')],check=True)
    subprocess.run([a.java,'-cp',tmp,'io.github.qilin1066.wiiparty.MessagesTest'],check=True)
    # What a power cut or a program Android ends would spoil (Durable, WorkNote).
    subprocess.run([a.javac,'-encoding','UTF-8','-d',tmp,
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/Durable.java'),
                    str(root/'tools/player-kit/android/app/src/main/java/io/github/qilin1066/wiiparty/WorkNote.java'),
                    str(root/'tools/tests/android/DurableTest.java')],check=True)
    subprocess.run([a.java,'-Dqilin.pause=1','-cp',tmp,'io.github.qilin1066.wiiparty.DurableTest'],check=True)
