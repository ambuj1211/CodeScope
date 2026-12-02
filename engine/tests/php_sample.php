<?php
namespace App\Service;

use App\Models\User;
use App\Support\Logger as AuditLogger;
use Vendor\Package\External;

class AccountService
{
    private User $user;

    public function load(int $id): User
    {
        AuditLogger::info("loading");
        return new User();
    }
}
