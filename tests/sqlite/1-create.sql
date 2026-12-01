-- tests/sqlite/1-create.sql: tables, indexes, joins, aggregates,
-- integer edges, text functions, transactions and rollback
create table customers(id integer primary key, name text not null, city text);
create table orders(id integer primary key, customer integer references customers(id),
                    item text, qty integer, price integer);
create index orders_customer on orders(customer);
create unique index customers_name on customers(name);
insert into customers(name, city) values ('Ada','London'),('Bob','Paris'),('Cyd','London'),('Dee',NULL);
insert into orders(customer,item,qty,price) values
  (1,'trit',3,100),(1,'tryte',1,2187),(2,'word',2,19683),(3,'trit',10,100),(3,'word',1,19683),(2,'tryte',5,2187);
select c.name, count(o.id), sum(o.qty*o.price) from customers c left join orders o on o.customer=c.id
  group by c.id order by c.name;
select item, sum(qty), min(price), max(price), avg(qty) from orders group by item order by item;
select city, group_concat(name, ',') from customers group by city order by city;
select name from customers where city like 'L%' order by name desc;
select name, case when city is null then 'nowhere' else upper(city) end from customers order by id;
select id, item from orders where price > (select avg(price) from orders) order by id;
select distinct item from orders order by 1;
select item, sum(qty) as n from orders group by item having n > 5 order by n desc;
select 9223372036854775807, -9223372036854775808, 4294967296*4294967295, -7/2, -7%3, 7/-2,
       1<<62, (1<<63)-1, abs(-3), max(3,7,5), 0x7fffffff+1, -2147483648-1;
select length('trinix'), substr('balanced ternary', 10), replace('a-b-c','-','+'), 'tri'||'nix',
       instr('abcdef','cd'), hex('AB'), quote('it''s'), printf('%05d|%-4s|%x', 42, 'ab', 255);
select typeof(1), typeof('a'), typeof(null), typeof(x'0102'), typeof(1.5), 1.5*2, 7.0/2;
begin;
insert into customers(name) values ('Eve');
select count(*) from customers;
rollback;
select count(*) from customers;
begin;
insert into customers(name, city) values ('Fay','Rome');
commit;
savepoint s1;
delete from orders where qty>4;
select count(*) from orders;
rollback to s1;
release s1;
select count(*) from orders;
insert or ignore into customers(name) values ('Ada');
select count(*) from customers;
update orders set qty = qty+1 where item='trit';
select sum(qty) from orders;
pragma integrity_check;
