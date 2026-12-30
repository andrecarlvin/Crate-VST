"""Stand-in for archive.org and Discogs, so the digging code can be tested offline. Usage: mock_server.py PORT track.mp3"""
import json, sys
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import urlparse, parse_qs
mp3 = open(sys.argv[2], 'rb').read()
class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, body, code=200, kind='application/json'):
        b = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code); self.send_header('Content-Type', kind); self.send_header('Content-Length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        u = urlparse(self.path); q = parse_qs(u.query)
        if u.path == '/advancedsearch.php':
            assert 'subject:("Funk")' in q['q'][0] and '1970 TO 1979' in q['q'][0], q
            cc = 'https://creativecommons.org/licenses/'
            d = lambda i, l: {'identifier': i, 'title': 'Night Bus', 'creator': ['Mock Band'], 'year': '1974', 'licenseurl': l, 'subject': ['funk', 'soul'], 'downloads': 40}
            return self.send({'response': {'numFound': 4, 'docs': [d('a1', cc+'by/4.0/'), d('a2', cc+'by-nc/4.0/'), d('a3', 'https://creativecommons.org/publicdomain/mark/1.0/'), d('a4', cc+'by-nd/3.0/')]}})
        if u.path.startswith('/metadata/'):
            return self.send({'files': [{'name': 'cover.jpg'}, {'name': 'side one/01 night bus & more.mp3', 'length': '60.0', 'size': str(len(mp3)), 'title': 'Night Bus'}]})
        if u.path.startswith('/download/'):
            assert self.path.endswith('/side%20one/01%20night%20bus%20%26%20more.mp3'), self.path
            return self.send(mp3, 200, 'audio/mpeg')
        if self.headers.get('Authorization') != 'Discogs token=abc': return self.send({'message': 'no'}, 401)
        if u.path == '/masters/7': return self.send({'main_release': 70})
        if u.path == '/database/search':
            if 'format' in q:       # a pasted search link
                assert {k: v[0] for k, v in q.items()} == {'type': 'release', 'per_page': '100', 'page': '1', 'q': 'funk', 'style': 'Soul,Rhythm & Blues', 'year': '1970-1979', 'format': 'Vinyl,7"', 'country': 'US', 'sort': 'want', 'sort_order': 'desc'}, q
                r = lambda i, h: {'id': i, 'title': 'Funk %d - Album' % i, 'year': '1974', 'uri': '/release/%d' % i, 'community': {'have': h, 'want': 5}}
                return self.send({'pagination': {'pages': 1}, 'results': [r(3, 1), r(4, 9000)]})
            if 'q' in q and q['q'][0] == 'songs only': return self.send({'pagination': {'pages': 1}, 'results': []})
            if 'q' in q or 'track' in q:
                x = lambda i, m, y, t: {'id': i, 'master_id': m, 'title': t, 'year': y, 'country': 'US', 'style': ['Industrial'], 'uri': '/release/%d' % i, 'community': {'have': 900, 'want': 5}}
                return self.send({'pagination': {'pages': 3}, 'results': [x(70, 7, '2008', 'Nine Inch Nails - The Slip'), x(71, 7, '2009', 'Nine Inch Nails - The Slip'), x(72, 0, '2008', 'Kevin MacLeod (2)* - Early Works')]})
            r = lambda i, h: {'id': i, 'title': 'Test Artist - Album %d' % i, 'year': '1974', 'country': 'Brazil', 'style': ['Funk'], 'uri': '/release/%d' % i, 'community': {'have': h, 'want': 5}}
            return self.send({'pagination': {'pages': 1}, 'results': [r(1, 12), r(2, 4000)]})
        if u.path == '/releases/70':
            a = [{'name': 'Nine Inch Nails', 'join': ''}]
            return self.send({'artists': a, 'videos': [{'uri': 'https://www.youtube.com/watch?v=aaaaaaaaaaa', 'title': 'Nine Inch Nails - Discipline', 'duration': 259}],
                'title': 'The Slip', 'year': 2008, 'country': 'US', 'uri': 'https://www.discogs.com/release/70', 'tracklist': [{'type_': 'heading', 'title': 'Side A'}, {'type_': 'track', 'position': 'A1', 'title': 'Discipline', 'duration': '4:19'},
                              {'type_': 'index', 'title': 'Suite', 'sub_tracks': [{'type_': 'track', 'title': 'Corona Radiata', 'duration': '7:33'}]},
                              {'type_': 'track', 'title': 'Zqxv Unfindable Wibble Song', 'duration': '3:00', 'artists': [{'name': 'Qwxz Nobody (3)', 'join': '&'}, {'name': 'Someone*', 'join': ''}]}]})
        if u.path.startswith('/releases/'): return self.send({'videos': [{'uri': 'https://example.com/v'}]})
        self.send({}, 404)
HTTPServer(('127.0.0.1', int(sys.argv[1])), H).serve_forever()
