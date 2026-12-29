"""The training runs of the profile-guided build (docs/PERFORMANCE.md, "The compiler learns from a race").

  python tools/pgo/train.py <build folder made with -DCRUISN_PGO=generate> <folder with modules/ and textures/> <settings file> [game ...]

Runs a race of every game hidden, one after the other (side by side the programs lock each other's counts), and merges
the counts into <build>/pgo/trained.pgd. The settings file is a test's: force feedback, outputs and sound off, rom_folder
set; its [video] section is what the program is made fast for. The save folders are the run's own.
"""
import os, shutil, subprocess, sys, time, glob

HERE = os.path.dirname(os.path.abspath(__file__))
GAMES = {  # game: pictures, arguments
    'rush': (1900, ['--autopilot']), 'rock': (1900, ['--autopilot']), 'rush2049': (2500, ['--inputs', os.path.join(HERE, 'rush2049.txt')]),
    'calspeed': (4800, ['--autopilot']), 'usa': (1500, ['--autoplay', '--autopilot']), 'world': (1500, ['--autoplay', '--autopilot']),
    'offroad': (1500, ['--autoplay', '--autopilot']), 'exotica': (4200, ['--inputs', os.path.join(HERE, 'exotica.txt')]),
    'cartfury': (4500, ['--inputs', os.path.join(HERE, 'cartfury.txt')])}


def main():
    build, package, ini = map(os.path.abspath, sys.argv[1:4])
    games = sys.argv[4:] or list(GAMES)
    work = os.path.join(build, 'pgo', 'run')
    os.makedirs(work, exist_ok=True)
    exe = os.path.join(work, 'train.exe')
    shutil.copy2(os.path.join(build, 'bin', 'Release', 'MidV Recomp Launcher.exe'), exe)
    shutil.copy2(ini, os.path.join(work, 'train.ini'))
    for d in ('modules', 'textures'):   # (links: the package's folder on the same drive; nothing in them is written)
        if os.path.isdir(os.path.join(package, d)) and not os.path.isdir(os.path.join(work, d)):
            shutil.copytree(os.path.join(package, d), os.path.join(work, d), copy_function=os.link)
    tools = max(glob.glob(r'C:\Program Files\Microsoft Visual Studio\2022\*\VC\Tools\MSVC\*\bin\Hostx64\x64'))
    shutil.copy2(os.path.join(tools, 'pgort140.dll'), work)
    pgd = os.path.join(build, 'pgo', 'trained.pgd')
    shutil.copy2(os.path.join(build, 'pgo', 'midv.pgd'), pgd)
    failed = []
    for g in games:
        frames, args = GAMES[g]
        out = os.path.join(work, g)
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        t = time.time()
        with open(os.path.join(out, 'out.txt'), 'w') as log:
            subprocess.run([exe, '--app', g, '--ini', 'train.ini', '--hidden', '--nvram', os.path.join(out, 'save'), '--shot', os.path.join(out, 'end.png'),
                            '--shot-frames', str(frames)] + args, cwd=work, env=dict(os.environ, VCPROFILE_PATH=out), stdout=log, stderr=log)
        counts = glob.glob(os.path.join(out, '*.pgc'))
        print('%-9s %3.0f s, %s' % (g, time.time() - t, 'counted' if counts else 'NO COUNTS'), flush=True)
        if not counts:
            failed.append(g)
        for c in counts:
            subprocess.run([os.path.join(tools, 'pgomgr.exe'), '/merge', c, pgd], check=True, stdout=subprocess.DEVNULL)
    if failed:
        sys.exit('without counts: ' + ' '.join(failed))
    print(pgd)


main()
