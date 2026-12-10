"""Write a custom track package (docs/CUSTOM_TRACKS.md section 3) from a LEV and VRM."""
import argparse
import hashlib, json, os, re, shutil, uuid


def canonical(manifest):
    m = dict(manifest)
    m['files'] = sorted(m['files'], key=lambda f: (f['role'], f['path']))
    return json.dumps(m, sort_keys=True, separators=(',', ':'), ensure_ascii=False).encode('utf-8')


def track_key(key, title):
    """The key Play Solo and seeds know a converted track by: its game's short name and its title,
    "mk64-rainbow-road", so two games' tracks of one name stay two tracks."""
    return key.split('/')[0] + '-' + re.sub(r'[^a-z0-9]+', '-', title.lower()).strip('-')


def build(lev, vrm, title, key, version, store, author='Decrypt', picture=None, game=None):
    """Install into <store>/<pin>/ and return the pin. key: "<game short name>/<course>", which fixes the
    package UUID. picture: the Mods screen's, as bytes (track_picture). game: the game a converted track
    comes from ("Mario Kart 64"): the Mods screen shows it, as the title is the track's own name."""
    files = []
    blobs = {}
    source = {'schema_version': 1, 'provider': 'ctr-decrypted', 'author': author}
    if game:
        source.update(game=game, track_key=track_key(key, title))
    source = json.dumps(source, separators=(',', ':'), ensure_ascii=False).encode('utf-8')
    blobs['metadata/decrypted-source.json'] = source
    files.append({'role': 'presentation', 'path': 'metadata/decrypted-source.json',
                  'sha256': hashlib.sha256(source).hexdigest(), 'bytes': len(source)})
    if picture:
        blobs['metadata/picture.ctp'] = picture
        files.append({'role': 'picture', 'path': 'metadata/picture.ctp',
                      'sha256': hashlib.sha256(picture).hexdigest(), 'bytes': len(picture)})
    for role, src in (('lev', lev), ('vrm', vrm)):
        data = open(src, 'rb').read()
        path = f'original/{role}.{role}'
        blobs[path] = data
        files.append({'role': role, 'path': path, 'sha256': hashlib.sha256(data).hexdigest(), 'bytes': len(data)})
    manifest = {
        'schema_version': 1,
        'package_uuid': str(uuid.uuid5(uuid.NAMESPACE_URL, 'ctr-decrypted:converted:' + key)),
        'version': version,
        'title': title,
        'compatibility': {'native_contract': 1, 'apworld_contract': 1},
        'files': files,
    }
    body = canonical(manifest)
    pin = hashlib.sha256(body).hexdigest()
    out = os.path.join(store, pin)
    if os.path.isdir(out):
        shutil.rmtree(out)
    for path, data in blobs.items():
        os.makedirs(os.path.dirname(os.path.join(out, path)), exist_ok=True)
        open(os.path.join(out, path), 'wb').write(data)
    open(os.path.join(out, 'manifest.json'), 'wb').write(body)
    return pin


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description="Build a custom track package and print its pin.")
    parser.add_argument("lev", help="source level file")
    parser.add_argument("vrm", help="source texture file")
    parser.add_argument("title", help="track name shown in the game")
    parser.add_argument("key", help="stable game/course key used for the package UUID")
    parser.add_argument("store", help="output directory for the pinned package")
    args = parser.parse_args()
    print(build(args.lev, args.vrm, args.title, args.key, '1.0.0', args.store))
