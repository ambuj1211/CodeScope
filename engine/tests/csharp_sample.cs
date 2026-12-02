using System;
using Example.Models;

namespace Sample.Service
{
    public class Account
    {
        public string Name { get; set; }
        private int balance;

        public Account(string name)
        {
            Name = name;
        }

        public string Load(string id)
        {
            return Helper.Load(id);
        }
    }
}
