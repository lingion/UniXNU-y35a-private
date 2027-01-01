"""Resolve guest absolute links without ever following them into the host root."""
from collections import deque
import errno
import os
from pathlib import Path
import stat


def metadata(path):
    s = os.lstat(path)
    kind = 'symlink' if stat.S_ISLNK(s.st_mode) else 'directory' if stat.S_ISDIR(s.st_mode) else 'file' if stat.S_ISREG(s.st_mode) else 'other'
    result = dict(host_path=str(path), kind=kind, uid=s.st_uid, gid=s.st_gid,
                  mode=oct(stat.S_IMODE(s.st_mode)), flags=getattr(s, 'st_flags', 0),
                  inode=s.st_ino, device=s.st_dev, size=s.st_size,
                  mtime_ns=s.st_mtime_ns, ctime_ns=s.st_ctime_ns)
    if kind == 'symlink':
        result['target'] = os.readlink(path)
    return result


class GuestFS:
    def __init__(self, root, var=None):
        self.root = Path(root).absolute()
        self.var = Path(var).absolute() if var else None
        for mount in (self.root, self.var):
            if mount is not None and (mount.is_symlink() or not mount.is_dir()):
                raise ValueError('mount root must be a real directory')

    def host(self, guest):
        if self.var is not None and (guest == '/private/var' or guest.startswith('/private/var/')):
            return self.var / guest[len('/private/var'):].lstrip('/')
        return self.root / guest.lstrip('/')

    def resolve(self, guest, follow_leaf=True):
        if not guest.startswith('/'):
            raise ValueError('guest path must be absolute')
        todo = deque(guest.split('/'))
        done = []
        links = []
        try:
            current = metadata(self.root)
            while todo:
                part = todo.popleft()
                if part in ('', '.'):
                    continue
                if part == '..':
                    if done:
                        done.pop()
                    current = metadata(self.host('/' + '/'.join(done)))
                    continue
                path = '/' + '/'.join(done + [part])
                current = metadata(self.host(path))
                if current['kind'] == 'symlink' and (follow_leaf or todo):
                    links.append(dict(path=path, target=current['target']))
                    if len(links) > 40:
                        raise OSError(errno.ELOOP, 'guest symlink limit exceeded', path)
                    target = current['target']
                    if target.startswith('/'):
                        done = []
                    todo.extendleft(reversed(target.split('/')))
                    continue
                done.append(part)
                if todo and current['kind'] != 'directory':
                    raise OSError(errno.ENOTDIR, 'guest component is not a directory', path)
            canonical = '/' + '/'.join(done)
            current = metadata(self.host(canonical))
            return dict(ok=True, requested=guest, canonical=canonical, links=links, **current)
        except OSError as exc:
            return dict(ok=False, requested=guest, links=links, errno=exc.errno,
                        error=str(exc), failed_path=locals().get('path', guest))
