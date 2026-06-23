# EAGLE Adaptive Speculative Controller

**ID**: 202605292229-01
**Categoria**: ottimizzazione
**Difficoltà**: Medio
**Approvata**: 2026-05-29T22:29:00
**Stato**: COMPLETATO — 2026-05-30

## Descrizione

Wrapper C++ che monitora VRAM, temperature e throughput della Tesla P40 in tempo reale,
regolando dinamicamente i parametri di EAGLE (num_draft, acceptance_threshold) per massimizzare
i tok/s senza surriscaldamento. Si integra come modulo nel llama-mtp inference C++.

**Obiettivo**: adattare i parametri di speculative decoding EAGLE in base allo stato termico
e di carico della GPU, mantenendo le prestazioni vicine al picco senza superare le soglie
di sicurezza (89°C throttle, 130W power limit).

## Architettura

```
┌──────────────────────────────────────────────────────────────┐
│                    EAGLE Adaptive Controller                  │
├──────────────────────────────────────────────────────────────┤
│                                                              │
│  ┌─────────────┐   ┌──────────────┐   ┌──────────────────┐  │
│  │  Monitor    │   │  Controller  │   │  EAGLE Params    │  │
│  │  Layer      │──▶│  Layer       │──▶│  Optimizer       │  │
│  └─────────────┘   └──────────────┘   └──────────────────┘  │
│       │                   │                    │             │
│       ▼                   ▼                    ▼             │
│  • GPU Temp     • PID/Heuristic    • num_draft (1-32)       │
│  • VRAM Used    • Reward function  • acceptance_threshold    │
│  • Util %       • Safety limits    • draft_min_tokens        │
│  • Power (W)    • State machine    • cooldown_period         │
│  • tok/s real   • Hysteresis       • max_tokens              │
│  • KV cache     • Drift detection  • warmup_steps            │
│                                                              │
├──────────────────────────────────────────────────────────────┤
│  NVML (libnvidia-ml)  │  HTTP API (llama-server :8090)      │
└──────────────────────────────────────────────────────────────┘
```

### Componenti

#### 1. NVML Monitor (`include/eagle/nvml_monitor.h` / `src/nvml_monitor.cpp`)
- Temperatura GPU (soglia critica: 89°C throttle, warning: 75°C)
- VRAM utilizzata / totale
- Utilizzazione GPU e memoria
- Power draw (W)
- Fallback: parsing di `nvidia-smi` se NVML non disponibile
- Target: CUDA1 = Tesla P40 (default gpu_index=1)

#### 2. HTTP Monitor (`include/eagle/http_monitor.h` / `src/http_monitor.cpp`)
- Health check llama-server
- Throughput reale (tok/s) via API completion
- Error rate e timeout

#### 3. Controller (`include/eagle/controller.h` / `src/controller.cpp`)
- **Modo normale**: num_draft=8, acceptance_threshold=0.5
- **Stress termico** (>75°C): riduce num_draft, aumenta threshold
- **Sottocarico** (<50% util, temp <60°C): aumenta num_draft
- **VRAM alta** (>95%): riduce num_draft per liberare spazio KV cache
- **Isteresi**: evita oscillazioni rapide tra stati
- **PID loop**: ottimizza num_draft per massimizzare tok/s

#### 4. EAGLE Params Optimizer (`include/eagle/params_optimizer.h` / `src/params_optimizer.cpp`)
- Aggiorna parametri in tempo reale
- Log di tutte le modifiche con timestamp
- Export config per integrazione con llama-mtp

#### 5. Logger (`src/logger.cpp`)
- Logging strutturato con livelli (INFO, WARN, ERROR, DEBUG)
- Output su file e console

#### 6. State Machine (`include/eagle/state_machine.h`)
- Transizioni tra stati: WARMUP → NORMAL → STRESS/IDLE → CRITICAL
- Funzioni di conversione state_to_string / string_to_state

## Struttura del progetto

```
eagle-adaptive-speculative-controller/
├── include/eagle/
│   ├── types.h              # Strutture dati, enum, config, logger interface
│   ├── state_machine.h      # state_to_string / string_to_state
│   ├── controller.h         # Controller class (PID + state machine)
│   ├── nvml_monitor.h       # NVML wrapper interface
│   ├── http_monitor.h       # HTTP monitor interface
│   └── params_optimizer.h   # Params optimizer + JSON parser
├── src/
│   ├── main.cpp             # Entry point, CLI, demo/live mode
│   ├── logger.cpp           # Logger implementation
│   ├── nvml_monitor.cpp     # NVML metrics
│   ├── http_monitor.cpp     # HTTP metrics
│   ├── controller.cpp       # Control logic
│   └── params_optimizer.cpp # Config I/O
├── tests/
│   ├── test_common.h        # Utility e fixture per test
│   ├── test_monitor.cpp     # Monitor tests
│   ├── test_controller.cpp  # Controller tests
│   ├── test_params.cpp      # Params tests
│   └── test_runner.cpp      # Test runner principale
├── scripts/
│   └── benchmark.sh         # Script benchmark
├── build/                   # Compilation output
├── config.json              # Configuration file
├── Makefile                 # Build system
├── README.md                # This file
├── PROGRESS.md              # Development progress
├── TASK.md                  # Task definition
└── worker-log.txt           # Log esecuzione worker
```

## Requisiti

- **Compilatore**: g++ 13+ (C++17)
- **CUDA Toolkit**: 12.x (per NVML linking)
- **Librerie**: libnvidia-ml, libcurl
- **Runtime**: llama-server attivo su porta configurabile (default :8090)
- **Python 3.12**: per script di test e analisi

## Build

```bash
make              # Compila eagle-controller
make clean        # Pulisce build/
make test         # Compila ed esegue test unitari
make integration-test  # Test integrazione con server attivo
```

## Utilizzo

```bash
# Modalità live (metriche reali da GPU e server)
./eagle-controller --config config.json --mode live --duration 120

# Modalità demo (metriche simulate, nessun server NVML richiesto)
./eagle-controller --config config.json --mode demo --duration 60

# Modalità demo con durata personalizzata
./eagle-controller --mode demo --duration 30
```

### Opzioni CLI

| Opzione | Descrizione | Default |
|---------|-------------|---------|
| `--config <path>` | Path al file config.json | `config.json` |
| `--mode <mode>` | Modalità: `live` o `demo` | `live` |
| `--duration <s>` | Durata in secondi | `60` |

## Config JSON

Il file `config.json` definisce tutti i parametri di controllo:

```json
{
    "server_url": "http://127.0.0.1:8090",
    "poll_interval_ms": 2000,
    "temp_warning_c": 75.0,
    "temp_critical_c": 85.0,
    "vram_warning_pct": 95.0,
    "power_limit_w": 130.0,
    "states": {
        "NORMAL": { "num_draft": 8,  "acceptance_threshold": 0.5, "draft_min_tokens": 3, "max_tokens": 256 },
        "STRESS": { "num_draft": 4,  "acceptance_threshold": 0.7, "draft_min_tokens": 2, "max_tokens": 128 },
        "IDLE":   { "num_draft": 16, "acceptance_threshold": 0.3, "draft_min_tokens": 5, "max_tokens": 512 },
        "CRITICAL": { "num_draft": 2, "acceptance_threshold": 0.85,"draft_min_tokens": 1, "max_tokens": 64 }
    },
    "pid": { "kp": 1.0, "ki": 0.1, "kd": 0.05, "setpoint": 42.0 },
    "hysteresis_pct": 5.0,
    "cooldown_steps": 3,
    "warmup_steps": 10,
    "num_samples": 100,
    "demo_duration_s": 60,
    "log_file": "eagle-controller.log",
    "output_file": "eagle_params.json"
}
```

## Stati di controllo

| Stato | Condizione | num_draft | acceptance_threshold |
|-------|-----------|-----------|---------------------|
| WARMUP | Raccolta baseline (primi N tick) | 8 | 0.5 |
| NORMAL | Operazione standard | 8 | 0.5 |
| STRESS | Temp >75°C o VRAM >95% | 4 | 0.7 |
| IDLE | Util <50% e temp <60°C | 16 | 0.3 |
| CRITICAL | Temp >85°C o power limit | 2 | 0.85 |

## Integrazione con llama-mtp

L'output `eagle_params.json` contiene i parametri correnti in formato JSON,
leggibile dal processo llama-mtp per aggiornare i parametri EAGLE senza riavvio.

Formato output:
```json
{
    "timestamp": 1717000000,
    "state": "NORMAL",
    "num_draft": 8,
    "acceptance_threshold": 0.5,
    "draft_min_tokens": 3,
    "max_tokens": 256
}
```

## Test

```bash
# Unit test (controller + params, no system deps)
make unit-test

# Full test suite (includes monitor tests, needs libnvidia-ml, libcurl)
make test

# Integration test (requires llama-server on :8090)
make integration-test
```

## Stato

**COMPLETATO** — 2026-05-30

Tutte e 4 le fasi sono state completate:
1. Analisi e design — header + Makefile + config + README
2. Implementazione core — 6 sorgenti C++ completati
3. Test e benchmark — 4 file test + script benchmark
4. Documentazione — README, PROGRESS, vault
