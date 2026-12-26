#!/usr/bin/env python3
"""Локальная тестовая сборка HeatControl (без смены публичной версии).

Увеличивает kBuildNumber в include/BuildNumber.h, собирает exe и готовит
локальный репозиторий нового формата:
  <out>/update.json
  <out>/<версия>/HeatControl-update-<версия>.zip
В корневом update.json ставится allow_same_version=true и новый build.
Указывайте эту папку в Настройки → Общие параметры → Локальная папка обновлений.

Использование: python tools/build_local_update.py [--out release/local-test] [--no-build]
              [--legacy-compat]
--legacy-compat дополнительно кладёт рядом <out>-legacy плоский старый формат
с allow_same_version=true — только для первого перехода старой установленной
версии на новый формат.
"""
from __future__ import annotations
import argparse, json, re, shutil, subprocess, sys, tempfile
from pathlib import Path

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=str(Path(__file__).resolve().parent.parent / 'release' / 'local-test'))
    ap.add_argument('--no-build', action='store_true')
    ap.add_argument('--legacy-compat', action='store_true',
                    help='дополнительно собрать <out>-legacy в старом плоском формате для перехода')
    args = ap.parse_args()
    root = Path(__file__).resolve().parent.parent
    bn = root / 'include' / 'BuildNumber.h'
    text = bn.read_text(encoding='utf-8')
    m = re.search(r'kBuildNumber\s*=\s*(\d+)', text)
    if not m: raise SystemExit('Не найден kBuildNumber в BuildNumber.h')
    build = int(m.group(1)) + 1
    bn.write_text(re.sub(r'kBuildNumber\s*=\s*\d+', f'kBuildNumber = {build}', text), encoding='utf-8', newline='\n')
    print(f'Номер сборки: {build}')
    if not args.no_build:
        rc = subprocess.run(['mingw32-make', '-j4'], cwd=root).returncode
        if rc: raise SystemExit(rc)
    version = re.search(r'kAppVersion\s*=\s*"([^"]+)"', (root/'include'/'Version.h').read_text(encoding='utf-8')).group(1)
    out = Path(args.out).resolve()
    with tempfile.TemporaryDirectory(prefix='hc_local_stage_') as td:
        stage = Path(td)
        rc = subprocess.run([sys.executable, str(root/'tools'/'make_release.py'), '--out', str(stage), '--no-setup'], cwd=root).returncode
        if rc: raise SystemExit(rc)
        src = stage / version
        updates_src = stage / 'updates'
        out.mkdir(parents=True, exist_ok=True)
        # Убираем старые плоские файлы прежнего формата, чтобы local-test
        # имел ровно ту же структуру, что и сервер/Яндекс.
        for name in ('HeatControl.exe', 'help.zip', 'resources.zip'):
            old = out / name
            if old.is_file():
                old.unlink()
        shutil.copy2(updates_src/'update.json', out/'update.json')
        out_version = out / version
        out_version.mkdir(parents=True, exist_ok=True)
        for package in (updates_src / version).glob('*.zip'):
            shutil.copy2(package, out_version / package.name)
        manifest = json.loads((out/'update.json').read_text(encoding='utf-8'))
        manifest['allow_same_version'] = True
        (out/'update.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2)+'\n', encoding='utf-8', newline='\n')
        if args.legacy_compat:
            legacy_out = out.with_name(out.name + '-legacy')
            legacy_out.mkdir(parents=True, exist_ok=True)
            for name in ('HeatControl.exe', 'help.zip', 'resources.zip'):
                shutil.copy2(src/name, legacy_out/name)
            legacy_manifest = json.loads((src/'update.json').read_text(encoding='utf-8'))
            legacy_manifest['build'] = build
            legacy_manifest['allow_same_version'] = True
            (legacy_out/'update.json').write_text(
                json.dumps(legacy_manifest, ensure_ascii=False, indent=2)+'\n',
                encoding='utf-8', newline='\n')
            print(f'Старый формат для перехода: {legacy_out}')
    print(f'Локальная сборка {version} build {build}: {out}')
    print('Укажите эту папку в Настройки → Общие параметры → Локальная папка обновлений')

if __name__ == '__main__':
    try: sys.stdout.reconfigure(encoding='utf-8')
    except Exception: pass
    main()
