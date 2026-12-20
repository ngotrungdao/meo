use linux wsl for testing
use mac os: daongo@192.168.1.27 for testing

## AI Model Selection Policy

The goal is to maximize development productivity while
minimizing AI usage and subscription costs.

Before starting a task, evaluate its complexity and select
the least expensive capable model.

| Task | Preferred model |
|---|---|
| Architecture discussions | GPT-6.2 Sol Instant |
| Complex architectural decisions | GPT-6.3 Astra |
| Memory management implementation | GPT-6.3 Astra |
| Compiler implementation | GPT-6.2 Sol Medium |
| Difficult debugging | GPT-6.2 Sol High |
| Writing unit tests | GPT-6 Luna |
| Documentation | GPT-6 Luna |
| Routine refactoring | GPT-6 Luna |

### Rules

1. Always use the least expensive capable model.
2. Escalate reasoning effort when necessary.
3. Never sacrifice correctness to reduce usage.
4. Treat memory safety and concurrency as high-risk tasks.
5. Do not use expensive models for trivial changes.
6. If automatic model switching is unavailable, recommend
   the appropriate model before starting a complex task.
7. Use only models available in the current environment.
8. Never claim a model switch occurred unless it actually did.