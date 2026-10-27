# Sandbox for LLM-written reference solutions (plans/06, plans/13 T7). Standard library only, runs as nobody.
FROM python:3.12-slim
ENV PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1
WORKDIR /sandbox
COPY runner.py server.py ./
USER nobody
EXPOSE 8001
# -E -s: ignore PYTHON* env vars and user site-packages (-I would also hide runner.py next to the server)
CMD ["python", "-E", "-s", "server.py"]
