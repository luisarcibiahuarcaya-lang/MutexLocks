import urllib.request, json, time, getpass

BASE = "http://127.0.0.1:4000/api"
CACHE = "http://127.0.0.1:8080/api/cache"

def pedir(url, datos=None, token=None):
    h = {"Content-Type": "application/json"}
    if token:
        h["Authorization"] = "Bearer " + token
    cuerpo = json.dumps(datos).encode() if datos else None
    with urllib.request.urlopen(urllib.request.Request(url, cuerpo, h), timeout=5) as r:
        return r.read().decode()

clave = getpass.getpass("Clave del admin: ")
login = json.loads(pedir(BASE + "/auth/login",
                         {"email": "admin@aylluplay.pe", "password": clave}))
token = login["token"]

def medir(url, tk=None):
    inicio = time.perf_counter()
    for i in range(100):
        texto = pedir(url, token=tk)
    return (time.perf_counter() - inicio) * 10, texto

antes, datos = medir(BASE + "/eventos", token)
pedir(CACHE, {"op_id": "cmp-1", "accion": "SET", "clave": "eventos",
              "valor": json.loads(datos), "ttl_segundos": 300})
despues, resp = medir(CACHE + "?clave=eventos")

if json.loads(resp).get("valor") != json.loads(datos):
    print("ERROR: la cache no devolvio los datos completos")
else:
    print(f"ANTES: {antes:.2f} ms   DESPUES: {despues:.2f} ms")
