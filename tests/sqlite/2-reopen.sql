-- tests/sqlite/2-reopen.sql: the database file 1-create.sql left,
-- opened by a new process
select count(*) from customers;
select count(*) from orders;
select c.name, o.item, o.qty from orders o join customers c on c.id=o.customer order by o.id;
delete from orders where customer=2;
select count(*) from orders;
create table big(n integer);
with recursive cnt(x) as (select 1 union all select x+1 from cnt where x<500)
  insert into big select x*x from cnt;
select count(*), sum(n), max(n), min(n) from big;
select n from big where n % 97 = 0 order by n limit 5;
create index big_n on big(n);
select count(*) from big where n between 1000 and 100000;
pragma integrity_check;
