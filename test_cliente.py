import urllib.request
import json

URL = "http://127.0.0.1:8080"

def post(endpoint, data):
    body = json.dumps(data).encode('utf-8')
    req = urllib.request.Request(
        f"{URL}{endpoint}",
        data=body,
        headers={
            'Content-Type': 'application/json',
            'Content-Length': str(len(body)),
            'Connection': 'close'
        },
        method='POST'
    )
    try:
        with urllib.request.urlopen(req, timeout=3) as resp:
            return resp.getcode(), json.loads(resp.read().decode())
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read().decode())
    except Exception as e:
        return 500, {"error": str(e)}

def get(endpoint):
    req = urllib.request.Request(
        f"{URL}{endpoint}",
        headers={'Connection': 'close'}
    )
    try:
        with urllib.request.urlopen(req, timeout=3) as resp:
            return resp.getcode(), json.loads(resp.read().decode())
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read().decode())
    except Exception as e:
        return 500, {"error": str(e)}

print("\n--- 1. PROBANDO INSERCION (POST /api/cache) ---")
data = {
    "op_id": "op-20261102-001",
    "accion": "SET",
    "clave": "alumno_202114",
    "valor": {"nombre": "Yadira Llactahuamani", "escuela": "EPIIS - UNAMBA"},
    "ttl_segundos": 60
}
code, res = post("/api/cache", data)
print(f"Status HTTP {code}:", res)

print("\n--- 2. PROBANDO LECTURA (GET /api/cache?clave=alumno_202114) ---")
code, res = get("/api/cache?clave=alumno_202114")
print(f"Status HTTP {code}:", res)

print("\n--- 3. CONSULTANDO METRICAS (GET /api/status) ---")
code, res = get("/api/status")
print(f"Status HTTP {code}:", json.dumps(res, indent=2))