# Run inside the backend container for media and integration tests:
#   docker compose run --rm backend make test
.PHONY: test test-unit lint typecheck fmt eval-agent demo-manual demo-agent

test:
	pytest -q

test-unit:
	pytest -q tests/unit

lint:
	ruff check . && ruff format --check .

fmt:
	ruff check --fix . && ruff format .

typecheck:
	mypy app

# Compare models: make eval-agent MODEL=minimax-m2 RUNS=5
eval-agent:
	python -m scripts.eval_agent --model $(or $(MODEL),qwen3-small) --runs $(or $(RUNS),5)

demo-manual:
	python -m scripts.demo_manual

demo-agent:
	python -m scripts.demo_agent
