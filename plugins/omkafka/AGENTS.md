# AGENTS.md – omkafka output module

## Workflow & Skills

AI agents working on `omkafka` MUST follow the standardized skills in `.agent/skills/`:

- **Build**: Use [`rsyslog_build`](../../.agent/skills/rsyslog_build/SKILL.md) (requires `--enable-omkafka`).
- **Test**: Use [`rsyslog_test`](../../.agent/skills/rsyslog_test/SKILL.md).
  - **Policy**: Skip heavy integration tests (e.g., `./tests/omkafka.sh`) in sandboxes as they require a local Kafka cluster.
- **Doc**: Use [`rsyslog_doc`](../../.agent/skills/rsyslog_doc/SKILL.md).
- **Module**: Use [`rsyslog_module`](../../.agent/skills/rsyslog_module/SKILL.md) and keep `MODULE_METADATA.yaml` current.

## Module Specifics

- **Dependencies**: Ships events via `librdkafka`.
- **Diagnostics**: `impstats` exposes counters (submitted, failed, retry).
- **Review**: Changes to shared Kafka helpers in `runtime/` must be coordinated with `imkafka`.

## Tests without a broker

- `tests/omkafka-failedmsg-configcheck.sh` and its YAML companion: a configuration
  check leaves `failedMsgFile` alone.
- `tests/omkafka-shutdown-reports.sh` and its YAML companion: a delivery report
  that arrives while the Kafka handle is closed still reaches `errorFile`.
- `tests/omkafka-unreachable-shutdown.sh`: shutdown with an unreachable broker,
  and statistics are written to `statsFile`.
- `tests/omkafka-idle-hup.sh` and its YAML companion: a HUP before the first
  message, with `reopenOnHup="off"`.
- `tests/kafka-confparam-redact.sh` and its YAML companion (also need imkafka):
  messages never show the value of a `confParam` entry.
- `tests/omkafka-message-too-large.sh` and its YAML companion: a message larger
  than `message.max.bytes` goes to `errorFile` and does not block the action.

## Tests with a broker

- `tests/omkafka-batch-too-large-load.sh` and its YAML companion: no message is
  lost if messages arrive faster than those of refused batches can be sent again.
- `tests/omkafka-batch-too-large.sh`, `tests/omkafka-batch-too-large-shutdown.sh`
  and their YAML companions: the messages of a batch that the broker refuses as
  too large are sent again one by one, also during the shutdown. Only a message
  that is refused alone goes to `errorFile`.
