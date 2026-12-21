"""Decode a physical MX25L256 dump from byte zero. CSV on stdout."""
import csv, sys
from tools.zts.archive_zts import export

if __name__ == '__main__':
    with open(sys.argv[1], 'rb') as raw:
        sys.stdout.reconfigure(newline='')
        sys.exit(export(raw,csv.writer(sys.stdout)))
