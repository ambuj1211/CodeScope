from .helper import load_user


class AccountService:
    cache: dict = {}

    def load(self, key: str) -> dict:
        return load_user(key)


def run(key: str):
    service = AccountService()
    return service.load(key)
