import { loadUser } from "./typescript_helper";

export interface UserView
{
    id: string;
}

export class UserService
{
    load(id: string): string
    {
        return loadUser(id);
    }
}

export const loadCurrent = (id: string): string => loadUser(id);
