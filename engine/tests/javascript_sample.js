import { loadUser } from "./javascript_helper";

export class UserService {
    cache = new Map();

    load(id) {
        return loadUser(id);
    }
}

export function normalize(value) {
    return value.trim();
}

export const execute = id => loadUser(id);
