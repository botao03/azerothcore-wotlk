#!/usr/bin/env python3
"""Render configuration for a new installation without replacing existing files."""

import argparse
import getpass
import json
import os
from pathlib import Path
import re
import secrets
import shutil


def merge_synthiqbots_config(source_root, overrides):
    defaults = (source_root / 'modules/mod-ollama-chat/conf/mod_ollama_chat.conf.dist').read_text(encoding='utf-8')
    option = re.compile(r'^([A-Za-z][A-Za-z0-9_.]*)[ \t]*=.*$', re.MULTILINE)
    replacements = {match[1]: match[0] for match in option.finditer(overrides)}
    unknown = replacements.keys() - set(option.findall(defaults))
    if unknown:
        raise SystemExit('Unknown SynthiqBots options: ' + ', '.join(sorted(unknown)))
    return option.sub(lambda match: replacements.get(match[1], match[0]), defaults)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server-root', type=Path, required=True)
    parser.add_argument('--source-root', type=Path, required=True)
    parser.add_argument('--website-root', type=Path, required=True)
    parser.add_argument('--db-host', default='127.0.0.1')
    parser.add_argument('--db-port', type=int, default=3306)
    parser.add_argument('--db-user', default='acore_playerbot')
    parser.add_argument('--db-prefix', default='playerbot')
    parser.add_argument('--mysql', default='mysql')
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_]{0,39}', args.db_prefix):
        parser.error('Database prefix must contain only letters, digits and underscores.')
    if not 1 <= args.db_port <= 65535:
        parser.error('Invalid database port.')
    mysql = shutil.which(args.mysql)
    if not mysql:
        parser.error('Install the MySQL client or pass --mysql with its full path.')
    password = os.environ.get('ACORE_DB_PASSWORD') or getpass.getpass('New server database password: ')
    values = {
        'SERVER_ROOT': args.server_root.resolve().as_posix(),
        'SOURCE_ROOT': args.source_root.resolve().as_posix(),
        'WEBSITE_ROOT': args.website_root.resolve().as_posix(),
        'MYSQL_EXECUTABLE': Path(mysql).resolve().as_posix(),
        'DB_HOST': args.db_host, 'DB_PORT': str(args.db_port),
        'DB_USER': args.db_user, 'DB_PASSWORD': password, 'DB_PREFIX': args.db_prefix,
        'AGENT_BRIDGE_TOKEN': secrets.token_urlsafe(32),
    }
    if not password or any(any(c in value for c in '\r\n";') for value in values.values()):
        parser.error('Values must be nonempty and cannot contain quotes, semicolons or line breaks.')
    templates = Path(__file__).resolve().parent / 'templates'
    pending = {}
    for source in sorted(templates.rglob('*.in')):
        relative = source.relative_to(templates).with_suffix('')
        target = args.server_root.resolve() / 'etc' / relative
        content = source.read_text(encoding='utf-8')
        for key, value in values.items():
            content = content.replace('@' + key + '@', value)
        if re.search(r'@[A-Z_]+@', content):
            raise SystemExit('Unresolved template variable: ' + str(source))
        if relative == Path('modules/mod_ollama_chat.conf'):
            content = merge_synthiqbots_config(args.source_root.resolve(), content)
        pending[target] = content
    website_config = args.website_root.resolve() / 'config.json'
    settings = json.loads((args.website_root / 'config.example.json').read_text(encoding='utf-8'))
    settings['world_config'] = values['SERVER_ROOT'] + '/etc/worldserver.conf'
    settings['world_snapshot'] = values['SERVER_ROOT'] + '/run/website-world.csv'
    pending[website_config] = json.dumps(settings, indent=2) + '\n'
    existing = [str(path) for path in pending if path.exists()]
    if existing:
        raise SystemExit('Refusing to replace existing configuration: ' + ', '.join(existing))
    for folder in ('etc/modules', 'run', 'logs', 'data'):
        (args.server_root.resolve() / folder).mkdir(parents=True, exist_ok=True)
    for path, content in pending.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open('x', encoding='utf-8', newline='\n') as stream:
            if os.name != 'nt':
                os.fchmod(stream.fileno(), 0o600)
            stream.write(content)
    print('Fresh configuration created. No database was modified; no old credentials were copied.')


if __name__ == '__main__':
    main()
