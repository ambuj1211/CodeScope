module Store
  class Service
    VERSION = "1"

    def fetch(item)
      @last_item = item
      value = item.name
      normalize(value)
    end

    def self.normalize(value)
      value
    end
  end
end

require_relative "ruby_helper"
require "ruby_helper"
require_relative "../outside"
