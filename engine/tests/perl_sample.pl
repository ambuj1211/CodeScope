package Store::Service;
use strict;
use Store::Model::Item;
require "Store/Model/Item.pm";
require "../outside.pm";

our $VERSION = "1.0";

sub fetch_item {
    my ($id) = @_;
    my $item = Store::Model::Item->load($id);
    return normalize($item->name);
}

sub normalize {
    return shift;
}
