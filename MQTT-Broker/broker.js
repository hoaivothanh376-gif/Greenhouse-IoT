const aedes = require('aedes')();
const net = require('net');
const mysql = require('mysql2');
const http = require('http');
const ws = require('websocket-stream');

// ===============================
// MYSQL CONNECTION
// ===============================
const db = mysql.createConnection({
    host: 'localhost',
    user: '....',
    password: '....',
    database: 'iot_db'
});

db.connect((err) => {
    if (err) {
        console.error('❌ MySQL connection error:', err);
    } else {
        console.log('✅ Connected to MySQL');
    }
});

// ===============================
// MQTT TCP - PORT 1883 (For ESP32)
// ===============================
const server = net.createServer(aedes.handle);
server.listen(1883, () => {
    console.log('MQTT Broker running on port 1883 (TCP)');
});

// ===============================
// WEBSOCKET - PORT 9001 (For Web Dashboard)
// ===============================
const httpServer = http.createServer();
ws.createServer({ server: httpServer }, aedes.handle);

httpServer.listen(9001, () => {
    console.log('Aedes MQTT-WS listening on port 9001 (WebSocket)');
});

// ===============================
// AUTHENTICATION
// ===============================
aedes.authenticate = (client, username, password, callback) => {
    if (username === 'user1' && password && password.toString() === '123456') {
        callback(null, true);
    } else {
        callback(null, false);
    }
};

// ===============================
// LOG PUBLISH + SAVE TO MYSQL
// ===============================
aedes.on('publish', (packet, client) => {
    if (!client || packet.topic !== 'lab/sensor') return;

    try {
      
const payload = packet.payload.toString();
const data = JSON.parse(payload);

// Hiển thị chuỗi JSON nhận được từ ESP32
console.log('\n📩 Received MQTT message');
console.log('📌 Topic:', packet.topic);
console.log('📦 JSON data:');
console.log(JSON.stringify(data, null, 2));
let lastPrintTime = 0;
if (data.temp === undefined || data.hum === undefined) return;


        const sql = `
            INSERT INTO LOG 
            (device, temperature, humidity, soil_moisture, light, pump, fan, mist, lamp) 
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
        `;

        db.query(sql, [
            client.id,
            data.temp,
            data.hum,
            data.soil ?? null,
            data.light ?? null,
            data.pump ?? null,
            data.fan ?? null,
            data.mist ?? null,
            data.lamp ?? null
        ], (err, result) => {
            if (err) {
                console.error('❌ Insert error:', err);
            } else {
                console.log('✅ Data saved to MySQL. ID:', result.insertId);
            }
        });
    } catch (error) {
        console.error('❌ JSON error:', error.message);
    }
});