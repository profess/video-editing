import pytest
from fastapi.testclient import TestClient

from tests.conftest import register


def test_register_login_me(client: TestClient) -> None:
    headers = register(client, "bob")
    assert client.get("/api/auth/me", headers=headers).json()["username"] == "bob"

    res = client.post("/api/auth/login", json={"username": "bob", "password": "password123"})
    assert res.status_code == 200
    me = client.get("/api/auth/me", headers={"Authorization": f"Bearer {res.json()['token']}"}).json()
    assert me == {"id": me["id"], "username": "bob", "rating": 1200, "is_admin": False}


def test_duplicate_username_conflicts(client: TestClient) -> None:
    register(client, "bob")
    res = client.post("/api/auth/register", json={"username": "bob", "password": "password123"})
    assert res.status_code == 409


def test_wrong_password_and_unknown_user_look_identical(client: TestClient) -> None:
    register(client, "bob")
    wrong = client.post("/api/auth/login", json={"username": "bob", "password": "wrongpass1"})
    unknown = client.post("/api/auth/login", json={"username": "nobody", "password": "wrongpass1"})
    assert wrong.status_code == unknown.status_code == 401
    assert wrong.json() == unknown.json()


@pytest.mark.parametrize(
    "body",
    [
        {"username": "ab", "password": "password123"},  # too short
        {"username": "bad name!", "password": "password123"},  # illegal chars
        {"username": "bob", "password": "short"},
    ],
)
def test_register_validation(client: TestClient, body: dict) -> None:
    assert client.post("/api/auth/register", json=body).status_code == 422


@pytest.mark.parametrize(
    ("method", "path"),
    [
        ("get", "/api/auth/me"),
        ("get", "/api/tasks"),
        ("get", "/api/tasks/1"),
        ("post", "/api/matches"),
        ("get", "/api/matches/1"),
        ("post", "/api/matches/1/submit"),
    ],
)
def test_protected_routes_require_token(client: TestClient, method: str, path: str) -> None:
    assert getattr(client, method)(path).status_code == 401
    bad = {"Authorization": "Bearer not-a-jwt"}
    assert getattr(client, method)(path, headers=bad).status_code == 401


def test_health_checks_the_database_and_optionally_the_provider(client: TestClient) -> None:
    assert client.get("/api/health").json()["status"] == "ok"
    deep = client.get("/api/health?deep=1").json()
    assert deep["llm"] == "fake" and deep["status"] == "ok"  # tests never reach the real provider
