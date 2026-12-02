const http = require('http');
const fs = require('fs');
const path = require('path');

const server = http.createServer((req, res) => {
    if (req.url === '/' || req.url === '/greenhouse.html') {
        const filePath = path.join(__dirname, 'greenhouse.html');

        fs.readFile(filePath, 'utf8', (err, data) => {
            if (err) {
                res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' });
                res.end('Khong doc duoc file HTML: ' + err.message);
                return;
            }
            res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' });
            res.end(data);
        });
    } else {
        res.writeHead(404, { 'Content-Type': 'text/html; charset=utf-8' });
        res.end('<h1>404 - Khong tim thay trang</h1>');
    }
});

server.listen(3000, '0.0.0.0', () => {
    console.log('Web Server dang chay tai port 3000 (http://localhost:3000)');
});