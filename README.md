# P8: Servidor de Caché LRU y Sincronización Offline (Mutex / RWLocks)

Microservicio concurrente desarrollado en **C (POSIX Threads)** como demonio nativo de **Linux (`systemd`)** para optimizar latencia y garantizar tolerancia a fallos sin conexión en aplicaciones web de Interacción Humano-Computador (IHC).

* **Universidad:** Universidad Nacional Micaela Bastidas de Apurímac (UNAMBA)
* **Escuela Profesional:** Ingeniería Informática y Sistemas (EPIIS)
* **Curso:** Sistemas Operativos
* **Integrantes:** Luis Fernando Arcibia Huarcaya, Yadira Llactahuamani Cahuana y Kerwin Rodolfo Torvisco Salas
* **Docente:** Betsabe Milagros Ccolqque Ruiz
* **Integración IHC:**
  * **G7 (AylluPlay - Eventos Deportivos):** Puerto `:3007`
  * **G13 (Wydovibe / ChatMod - Mensajería y Traducción):** Puerto `:3013`
  * **Microservicio P8 (Caché y Sincronización):** Puerto `:8080` (solo `127.0.0.1`)

---

## Estructura del Repositorio

* `/src`: Código fuente en C (`main.c`, `cache.c`, `journal.c`, `cJSON.c`)
* `/systemd`: Archivo de unidad systemd (`cache_p8.service`)
* `/scripts`: Script de despliegue automatizado (`setup.sh`) y medición Antes vs. Después (`comparar.py`)
* `/docs`: Informe Técnico en PDF (`Informe_Tecnico_P8.pdf`)
* `/slides`: Diapositivas ejecutivas de sustentación (`Diapositivas_P8_elegante.pptx`)
* `server_remoto.py`: backend remoto simulado (puerto 9090) para pruebas
* `test_cliente.py`: cliente de pruebas (POST, GET y `/api/status`)
* `Makefile`: compilación local (`make`)
* `README.md`: Manual de despliegue y uso

---

## 1. Despliegue Automatizado en Ubuntu Server

Clona el repositorio en el servidor Linux y ejecuta el script de instalación:

```bash
chmod +x scripts/setup.sh
sudo ./scripts/setup.sh
```

El script compila el binario con `-lpthread`, configura el firewall (`ufw`), instala la unidad `cache_p8.service` (cuotas `cgroups`: `MemoryMax=128M`, `CPUQuota=50%`) e inicia el servicio automáticamente en segundo plano. Puede ejecutarse desde cualquier directorio.

Para compilar y probar sin systemd: `make && ./cache_server` y, en otra terminal, `python3 test_cliente.py`.

---

## 2. Verificación del Demonio (`systemd`) y Resiliencia (`kill -9`)

### Comprobar estado activo y límites `cgroups`
```bash
sudo systemctl status cache_p8.service
systemd-cgtop -n 1 | grep cache_p8
```

### Ver logs en tiempo real (`journalctl`)
```bash
sudo journalctl -u cache_p8.service -f
```

### Prueba de recuperación automática ante fallo crítico
```bash
PID=$(pgrep cache_server)
echo "PID actual: $PID"
sudo kill -9 $PID
sleep 3
sudo systemctl status cache_p8.service
```

---

## 3. Pruebas de Endpoints y Sincronización Offline

### Consultar métricas en vivo (Caché, Journal y Locks)
```bash
curl -s http://localhost:8080/api/status
```

### Guardar dato en caché o encolar en disco (Modo Offline)
```bash
curl -X POST http://localhost:8080/api/cache \
  -H "Content-Type: application/json" \
  -d '{"op_id":"op_001","accion":"inscribir_participante","clave":"evento_1","valor":"Juan Perez","ttl_segundos":3600}'
```

### Consultar dato cacheado (`CACHE_HIT`)
```bash
curl -s "http://localhost:8080/api/cache?clave=evento_1"
```

### Verificar que el puerto solo escucha en loopback
```bash
ss -ltn | grep 8080     # debe mostrar 127.0.0.1:8080
sudo ufw status
```

---

## 4. Comparacion Antes vs. Despues

Con el backend de AylluPlay (4000) y el servidor de cache (8080) encendidos:

```bash
python scripts/comparar.py
```

## Pendientes

* Reenvio del journal al servidor remoto (las operaciones se conservan en disco).
* Integracion de AylluPlay y ChatMod con la cache.
