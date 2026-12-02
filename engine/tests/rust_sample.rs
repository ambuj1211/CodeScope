mod models;
use crate::models::User;

pub struct Account {
    pub name: String,
    balance: u64,
}

impl Account {
    pub fn load(id: u64) -> Account {
        Helper::load(id);
        Account { name: String::from("guest"), balance: 0 }
    }
}
