from fastapi import APIRouter, Depends, HTTPException, Request, status
from sqlalchemy import func, select
from sqlalchemy.exc import IntegrityError
from sqlalchemy.orm import Session

from app.auth import create_token, current_user, hash_password, verify_password
from app.config import settings
from app.db import get_db
from app.models import User
from app.schemas import Credentials, TokenOut, UserOut
from app.security.ratelimit import login_throttle

router = APIRouter(prefix="/api/auth", tags=["auth"])


def _client_ip(request: Request) -> str:
    # nginx overwrites X-Real-IP with the real peer address; the backend isn't reachable except through it.
    return request.headers.get("x-real-ip") or (request.client.host if request.client else "unknown")


@router.post("/register", response_model=TokenOut, status_code=status.HTTP_201_CREATED)
def register(body: Credentials, db: Session = Depends(get_db)) -> TokenOut:
    # Usernames are unique case-insensitively (plans/02): MariaDB's collation enforces it, this check makes
    # every database behave the same.
    if db.scalar(select(User.id).where(func.lower(User.username) == body.username.lower())) is not None:
        raise HTTPException(status.HTTP_409_CONFLICT, "username taken")
    user = User(username=body.username, password_hash=hash_password(body.password))
    db.add(user)
    try:
        db.commit()
    except IntegrityError:
        db.rollback()
        raise HTTPException(status.HTTP_409_CONFLICT, "username taken") from None
    return TokenOut(token=create_token(user.id), username=user.username)


@router.post("/login", response_model=TokenOut)
def login(body: Credentials, request: Request, db: Session = Depends(get_db)) -> TokenOut:
    keys = (f"user:{body.username.lower()}", f"ip:{_client_ip(request)}")
    if login_throttle.blocked(*keys):
        raise HTTPException(status.HTTP_429_TOO_MANY_REQUESTS, "too many failed attempts; try again later")
    user = db.scalar(select(User).where(func.lower(User.username) == body.username.lower()))
    if user is None or user.is_bot or not verify_password(body.password, user.password_hash):
        login_throttle.record_failure(*keys)
        raise HTTPException(status.HTTP_401_UNAUTHORIZED, "invalid username or password")
    login_throttle.reset(keys[0])
    return TokenOut(token=create_token(user.id), username=user.username)


@router.get("/me", response_model=UserOut)
def me(user: User = Depends(current_user)) -> UserOut:
    return UserOut(id=user.id, username=user.username, rating=user.rating, is_admin=settings.is_admin(user.username))
